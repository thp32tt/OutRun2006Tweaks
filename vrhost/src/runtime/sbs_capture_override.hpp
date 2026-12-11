#pragma once

// R19 single-owner classic-D3D9 SBS fallback.
//
// R18 proved the OpenXR swapchain, RTV, acquire/wait/release sequence and the
// production blit shader are healthy, while a second Desktop Duplication object
// created by the old R10 fallback fails with E_INVALIDARG.  The production
// StereoCompositor already owns the one and only IDXGIOutputDuplication object,
// so this layer no longer creates or acquires a second duplication at all.
//
// Production path:
//   StereoCompositor::Capture()
//     Desktop Duplication -> production source_ (host-owned D3D11 texture)
//     -> PublishProductionCapture() -> R19 Source (host-owned D3D11 texture)
//     -> split left/right -> dedicated OpenXR projection swapchain.
//
// The extra CopyResource is intentional: the fallback owns a stable snapshot
// and never depends on IDXGIResource/AcquireNextFrame lifetime.  The snapshot is
// accepted for gameplay only when its Desktop Duplication LastPresentTime QPC is
// at or after the complete game's Frame.v2 presentQpc.

#include "openxr_api_compat.hpp"
#include "fallback_projection_extent.hpp"

#ifdef xrEndFrame
#undef xrEndFrame
#endif
#ifdef xrDestroySession
#undef xrDestroySession
#endif

#include <TlHelp32.h>
#include <d3dcompiler.h>
#include <dxgi1_5.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>

namespace OutRunVrSbsCaptureOverride
{
    inline constexpr const char* BuildId = "R19-production-capture-reuse-20260916";
    inline constexpr wchar_t GameExeName[] = L"OR2006C2C.EXE";
    inline constexpr ULONGLONG PublishedSourceMaxAgeMs = 500;

    template <typename T>
    inline void ReleaseCom(T*& value)
    {
        if (value)
        {
            value->Release();
            value = nullptr;
        }
    }

    inline bool Enabled()
    {
        const char* value = std::getenv("OUTRUN_VR_CAPTURE_OVERRIDE");
        return !value || (std::strcmp(value, "0") != 0 &&
            _stricmp(value, "false") != 0 && _stricmp(value, "off") != 0);
    }

    inline DWORD FindGamePid()
    {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE)
            return 0;
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        DWORD pid = 0;
        if (Process32FirstW(snap, &entry))
        {
            do
            {
                if (_wcsicmp(entry.szExeFile, GameExeName) == 0)
                {
                    pid = entry.th32ProcessID;
                    break;
                }
            } while (Process32NextW(snap, &entry));
        }
        CloseHandle(snap);
        return pid;
    }

    struct WindowSearch
    {
        DWORD pid = 0;
        HWND best = nullptr;
        long long area = 0;
    };

    inline BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM param)
    {
        auto* state = reinterpret_cast<WindowSearch*>(param);
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != state->pid || !IsWindowVisible(hwnd))
            return TRUE;
        RECT r{};
        if (!GetClientRect(hwnd, &r))
            return TRUE;
        const long long w = r.right - r.left;
        const long long h = r.bottom - r.top;
        const long long area = w * h;
        if (w >= 320 && h >= 200 && area > state->area)
        {
            state->best = hwnd;
            state->area = area;
        }
        return TRUE;
    }

    inline HWND FindGameWindow()
    {
        WindowSearch state{};
        state.pid = FindGamePid();
        if (!state.pid)
            return nullptr;
        EnumWindows(EnumWindowsProc, reinterpret_cast<LPARAM>(&state));
        return state.best;
    }

    struct UvRect
    {
        float x = 0.f;
        float y = 0.f;
        float w = 1.f;
        float h = 1.f;
    };

    struct BlitParams
    {
        float uvScale[2];
        float uvOffset[2];
        float sdrWhiteScale;
        float sourceIsScRgb;
        float padding[2];
    };

    inline constexpr const char* BlitShader = R"HLSL(
Texture2D SourceTexture : register(t0);
SamplerState SourceSampler : register(s0);
cbuffer BlitParams : register(b0)
{
    float2 UvScale;
    float2 UvOffset;
    float SdrWhiteScale;
    float SourceIsScRgb;
    float2 Padding;
};
struct VSOut { float4 position : SV_Position; float2 uv : TEXCOORD0; };
VSOut VSMain(uint id : SV_VertexID)
{
    VSOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.position = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    o.uv = uv * UvScale + UvOffset;
    return o;
}
float3 SrgbToLinear(float3 c)
{
    return float3(
        c.r <= 0.04045 ? c.r / 12.92 : pow((c.r + 0.055) / 1.055, 2.4),
        c.g <= 0.04045 ? c.g / 12.92 : pow((c.g + 0.055) / 1.055, 2.4),
        c.b <= 0.04045 ? c.b / 12.92 : pow((c.b + 0.055) / 1.055, 2.4));
}
float4 PSMain(VSOut input) : SV_Target
{
    float4 src = SourceTexture.Sample(SourceSampler, input.uv);
    float3 linearColor = SourceIsScRgb > 0.5
        ? max(src.rgb, 0.0) / max(SdrWhiteScale, 0.001)
        : SrgbToLinear(saturate(src.rgb));
    return float4(saturate(linearColor), 1.0);
}
)HLSL";

    inline std::uint64_t NextSwapchainGeneration = 0;

    inline constexpr ULONGLONG SwapchainGpuDrainBudgetMs = 250;
    inline constexpr XrDuration SwapchainImageWaitBudgetNs = 5'000'000;
    inline bool FirstSwapchainGpuDrainFailureLogged = false;

    inline bool WaitForSwapchainGpuIdleBeforeDestroy() noexcept
    {
        if (!OutRunVrFinalTest::Device || !OutRunVrFinalTest::Context)
            return false;

        D3D11_QUERY_DESC queryDesc{};
        queryDesc.Query = D3D11_QUERY_EVENT;
        ID3D11Query* completion = nullptr;
        if (FAILED(OutRunVrFinalTest::Device->CreateQuery(
                &queryDesc, &completion)) || !completion)
        {
            OutRunVrFinalTest::Context->Flush();
            return false;
        }

        // D3D11 Flush only submits queued work; an event query + GetData is the
        // completion fence that proves all earlier immediate-context commands
        // have finished before OpenXR swapchain destruction. Bound only the
        // abnormal stall/device-loss path so teardown cannot hang forever.
        OutRunVrFinalTest::Context->End(completion);
        OutRunVrFinalTest::Context->Flush();
        const ULONGLONG start = GetTickCount64();
        HRESULT status = S_FALSE;
        while (status == S_FALSE)
        {
            status = OutRunVrFinalTest::Context->GetData(
                completion, nullptr, 0, 0);
            if (status != S_FALSE)
                break;

            const HRESULT removed =
                OutRunVrFinalTest::Device->GetDeviceRemovedReason();
            if (FAILED(removed))
            {
                status = removed;
                break;
            }
            if (GetTickCount64() - start >= SwapchainGpuDrainBudgetMs)
                break;
            SwitchToThread();
        }
        ReleaseCom(completion);
        return status == S_OK;
    }

    struct Swapchain
    {
        XrSwapchain handle = XR_NULL_HANDLE;
        std::uint64_t generation = 0;
        std::uint64_t committedGeneration = 0;
        // A complete R19/R13 write is not necessarily the R24 image whose
        // producer provenance was saved. Every new acquire retires that proof.
        bool visibleCacheOwned = false;
        // Nonzero only for a released image written from production desktop pixels.
        std::uint64_t capturedPixelGeneration = 0;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::uint32_t arraySize = 1;
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        std::vector<XrSwapchainImageD3D11KHR> images;
        std::vector<std::array<ID3D11RenderTargetView*, 2>> rtvs;
        bool acquired = false;
        bool waited = false;
        bool acquireFaulted = false;
        bool waitFaulted = false;
        bool releaseFaulted = false;
        bool gpuWorkSubmitted = false;
        std::uint32_t acquiredImage = 0;

        void NoteGpuWorkSubmitted() noexcept
        {
            gpuWorkSubmitted = true;
        }

        bool PrepareForParentSessionDestroy() noexcept
        {
            if (handle == XR_NULL_HANDLE || !gpuWorkSubmitted)
                return true;
            if (!WaitForSwapchainGpuIdleBeforeDestroy())
                return false;

            // Preserve the completion proof across a transient parent-session
            // destroy failure. No new swapchain GPU work can be submitted while
            // teardown is in progress, so a retry need not repeat this drain.
            gpuWorkSubmitted = false;
            return true;
        }

        void ForgetAfterParentSessionDestroy() noexcept
        {
            // A successful xrDestroySession owns destruction of all child
            // OpenXR handles. Drop only our local handle identity here and
            // release the D3D11 views/cache that can no longer be referenced.
            handle = XR_NULL_HANDLE;
            for (auto& pair : rtvs)
            {
                ReleaseCom(pair[0]);
                ReleaseCom(pair[1]);
            }
            rtvs.clear();
            images.clear();
            generation = 0;
            committedGeneration = 0;
            width = height = 0;
            arraySize = 1;
            format = DXGI_FORMAT_UNKNOWN;
            acquired = false;
            waited = false;
            acquireFaulted = false;
            waitFaulted = false;
            releaseFaulted = false;
            gpuWorkSubmitted = false;
            acquiredImage = 0;
        }

        bool Destroy(bool parentSessionDestroying = false)
        {
            if (handle != XR_NULL_HANDLE)
            {
                const bool gpuDrained =
                    !gpuWorkSubmitted || WaitForSwapchainGpuIdleBeforeDestroy();
                if (!gpuDrained)
                {
                    if (!FirstSwapchainGpuDrainFailureLogged)
                    {
                        FirstSwapchainGpuDrainFailureLogged = true;
                        std::cerr
                            << "[R19] swapchain GPU completion unproven; live destroy blocked and session teardown defers child cleanup to xrDestroySession\\n";
                    }
                    if (!parentSessionDestroying)
                        return false;

                    // xrDestroySession destroys child handles. On session teardown,
                    // do not violate xrDestroySwapchain's GPU-completion precondition;
                    // relinquish only the local handle and let the parent own cleanup.
                    handle = XR_NULL_HANDLE;
                }
                else
                {
                    // The event-query fence proved all application GPU commands
                    // that reference this swapchain are complete. Preserve that
                    // proof even if xrDestroySwapchain itself fails transiently,
                    // so a live destroy retry does not repeat the same bounded
                    // CPU/GPU drain before any new graphics work can be submitted.
                    gpuWorkSubmitted = false;
                    const XrResult result = ::xrDestroySwapchain(handle);
                    if (XR_FAILED(result) && !parentSessionDestroying)
                        return false;
                    handle = XR_NULL_HANDLE;
                }
            }

            // Live destroy is transactional: keep the existing image/RTV set and
            // dimensions intact until GPU completion and handle destruction both
            // succeed. A failed resize/recreate can then retry without discarding
            // the still-owned swapchain resources.
            for (auto& pair : rtvs)
            {
                ReleaseCom(pair[0]);
                ReleaseCom(pair[1]);
            }
            rtvs.clear();
            images.clear();
            generation = 0;
            committedGeneration = 0;
            width = height = 0;
            arraySize = 1;
            format = DXGI_FORMAT_UNKNOWN;
            acquired = false;
            waited = false;
            acquireFaulted = false;
            waitFaulted = false;
            releaseFaulted = false;
            gpuWorkSubmitted = false;
            acquiredImage = 0;
            return true;
        }
    };

    inline HWND GameWindow = nullptr;
    inline DWORD CaptureGamePid = 0;
    // Token issued by the sole production duplication owner. No rebind or
    // retry makes retained pixels visible without a new, matching publication.
    inline std::uint64_t ProductionCaptureGeneration = 0;
    inline HMONITOR TargetMonitor = nullptr;
    inline RECT OutputDesktop{};
    inline ID3D11Texture2D* Source = nullptr;
    inline ID3D11ShaderResourceView* SourceSrv = nullptr;
    inline std::uint32_t SourceWidth = 0;
    inline std::uint32_t SourceHeight = 0;
    inline DXGI_FORMAT SourceFormat = DXGI_FORMAT_UNKNOWN;
    inline bool HaveSource = false;
    inline float SdrWhiteScale = 1.f;
    inline ULONGLONG LastProductionPublishMs = 0;
    inline std::int64_t LastProductionPresentQpc = 0;

    inline ID3D11VertexShader* Vs = nullptr;
    inline ID3D11PixelShader* Ps = nullptr;
    inline ID3D11SamplerState* Sampler = nullptr;
    inline ID3D11Buffer* ConstantBuffer = nullptr;
    inline Swapchain Projection{};
    inline Swapchain Theater{};
    inline XrSpace ViewSpace = XR_NULL_HANDLE;

    inline OutRunVR::SharedRenderFrameState LastStereoFrame{};
    inline bool LastStereoFrameValid = false;
    inline ULONGLONG LastStereoFrameMs = 0;

    inline bool FrameRunIdentityValid(
        const OutRunVR::SharedRenderFrameState& frame) noexcept
    {
        return frame.reserved[OutRunVR::RenderFrameRunGenerationIndex] != 0 &&
            frame.clientPid != 0;
    }

    inline bool SameProducerRun(
        const OutRunVR::SharedRenderFrameState& a,
        const OutRunVR::SharedRenderFrameState& b) noexcept
    {
        return FrameRunIdentityValid(a) && FrameRunIdentityValid(b) &&
            a.reserved[OutRunVR::RenderFrameRunGenerationIndex] ==
                b.reserved[OutRunVR::RenderFrameRunGenerationIndex] &&
            a.clientPid == b.clientPid;
    }

    inline void InvalidateStereoFrameCache() noexcept
    {
        LastStereoFrame = {};
        LastStereoFrameValid = false;
        LastStereoFrameMs = 0;
    }

    inline std::uint64_t EndFrames = 0;
    inline std::uint64_t CaptureFresh = 0;
    inline std::uint64_t CaptureTimeout = 0;
    inline std::uint64_t CaptureFailure = 0;
    inline std::uint64_t ProductionPublishes = 0;
    inline std::uint64_t SourceQpcRejects = 0;
    inline std::uint64_t ProjectionAttempts = 0;
    inline std::uint64_t ProjectionSuccess = 0;
    inline std::uint64_t TheaterAttempts = 0;
    inline std::uint64_t TheaterSuccess = 0;

    // Immediate R19 -> R24 diagnostic receipt. This records what R19 actually
    // handed to the final OpenXR call; it never changes the submitted layers.
    inline std::uint64_t LastEndFrameReceiptSerial = 0;
    inline bool LastEndFrameReceiptReplaced = false;
    inline bool LastEndFrameReceiptProjection = false;
    inline std::uint32_t LastEndFrameReceiptFrameId = 0;
    inline std::uint32_t LastEndFrameReceiptPoseSequence = 0;
    inline std::uint32_t LastEndFrameReceiptLayerCount = 0;
    inline XrResult LastEndFrameReceiptResult = XR_SUCCESS;

    inline void RecordEndFrameReceipt(
        bool replaced, bool projection,
        std::uint32_t frameId, std::uint32_t poseSequence,
        std::uint32_t layerCount, XrResult result) noexcept
    {
        ++LastEndFrameReceiptSerial;
        LastEndFrameReceiptReplaced = replaced;
        LastEndFrameReceiptProjection = projection;
        LastEndFrameReceiptFrameId = projection ? frameId : 0;
        LastEndFrameReceiptPoseSequence = projection ? poseSequence : 0;
        LastEndFrameReceiptLayerCount = layerCount;
        LastEndFrameReceiptResult = result;
    }

    inline std::uint64_t MainProjectionSeen = 0;
    inline std::uint64_t MainQuadSeen = 0;
    inline ULONGLONG LastSummaryMs = 0;
    inline bool CaptureInfoLogged = false;
    inline bool ProjectionLogged = false;
    inline bool TheaterLogged = false;
    inline bool FirstQpcRejectLogged = false;

    inline void RetireProductionCapture(std::uint64_t nextGeneration) noexcept
    {
        ProductionCaptureGeneration = nextGeneration;
        HaveSource = false;
        GameWindow = nullptr;
        CaptureGamePid = 0;
        TargetMonitor = nullptr;
        OutputDesktop = {};
        LastProductionPublishMs = 0;
        LastProductionPresentQpc = 0;
        // R24 can bypass CaptureDesktop and reuse a released swapchain image.
        // Revoke only desktop-derived receipts, never a DirectGPU SafeEye or
        // an independently rendered emergency color.
        for (auto* chain : {&Projection, &Theater})
            if (chain->capturedPixelGeneration != 0)
            {
                chain->committedGeneration = 0;
                chain->capturedPixelGeneration = 0;
            }
    }

    inline bool CapturePixelsCurrent(std::uint64_t generation) noexcept
    {
        if (!generation || generation != ProductionCaptureGeneration || !HaveSource)
            return false;
        DWORD owner = 0;
        if (GameWindow && GetWindowThreadProcessId(GameWindow, &owner) &&
            owner == CaptureGamePid && TargetMonitor &&
            MonitorFromWindow(GameWindow, MONITOR_DEFAULTTONULL) == TargetMonitor)
            return true;
        // Direct-only ticks can reach a cached R24 image without calling the
        // desktop producer first. Once its binding changed, do not resurrect
        // it even if the window subsequently moves back to the same monitor.
        RetireProductionCapture(ProductionCaptureGeneration);
        return false;
    }

    inline void ResetCapture()
    {
        RetireProductionCapture(0);
        ReleaseCom(SourceSrv);
        ReleaseCom(Source);
        TargetMonitor = nullptr;
        OutputDesktop = {};
        SourceWidth = SourceHeight = 0;
        SourceFormat = DXGI_FORMAT_UNKNOWN;
        HaveSource = false;
        LastProductionPublishMs = 0;
        LastProductionPresentQpc = 0;
        CaptureInfoLogged = false;
    }

    inline void ResetAll(bool parentSessionDestroying = false)
    {
        Projection.Destroy(parentSessionDestroying);
        Theater.Destroy(parentSessionDestroying);
        if (ViewSpace != XR_NULL_HANDLE)
        {
            ::xrDestroySpace(ViewSpace);
            ViewSpace = XR_NULL_HANDLE;
        }
        ResetCapture();
        ReleaseCom(ConstantBuffer);
        ReleaseCom(Sampler);
        ReleaseCom(Ps);
        ReleaseCom(Vs);
        InvalidateStereoFrameCache();
    }

    inline bool EnsureSource(const D3D11_TEXTURE2D_DESC& desc)
    {
        if (!OutRunVrFinalTest::Device)
            return false;
        if (Source && SourceSrv && SourceWidth == desc.Width &&
            SourceHeight == desc.Height && SourceFormat == desc.Format)
            return true;

        D3D11_TEXTURE2D_DESC d{};
        d.Width = desc.Width;
        d.Height = desc.Height;
        d.MipLevels = 1;
        d.ArraySize = 1;
        d.Format = desc.Format;
        d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_DEFAULT;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        // Build the replacement source off to the side. A transient allocation
        // or SRV failure must not discard the last complete capture bundle;
        // its timestamp stays unchanged, so normal freshness rules still bound
        // how long that prior frame can be used.
        ID3D11Texture2D* pendingSource = nullptr;
        HRESULT hr = OutRunVrFinalTest::Device->CreateTexture2D(
            &d, nullptr, &pendingSource);
        if (FAILED(hr) || !pendingSource)
        {
            ReleaseCom(pendingSource);
            return false;
        }

        D3D11_SHADER_RESOURCE_VIEW_DESC vd{};
        vd.Format = d.Format;
        vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        vd.Texture2D.MipLevels = 1;
        ID3D11ShaderResourceView* pendingSourceSrv = nullptr;
        hr = OutRunVrFinalTest::Device->CreateShaderResourceView(
            pendingSource, &vd, &pendingSourceSrv);
        if (FAILED(hr) || !pendingSourceSrv)
        {
            ReleaseCom(pendingSourceSrv);
            ReleaseCom(pendingSource);
            return false;
        }

        ReleaseCom(SourceSrv);
        ReleaseCom(Source);
        Source = pendingSource;
        SourceSrv = pendingSourceSrv;
        SourceWidth = d.Width;
        SourceHeight = d.Height;
        SourceFormat = d.Format;
        CaptureInfoLogged = false;
        return true;
    }

    // Called from the production StereoCompositor immediately after its sole
    // IDXGIOutputDuplication frame has been copied into production source_.
    // No duplication COM object crosses this boundary.
    inline bool PublishProductionCapture(ID3D11Texture2D* productionSource,
        const RECT& outputDesktop, HMONITOR monitor, float sdrWhiteScale,
        std::int64_t lastPresentQpc, std::uint64_t generation,
        HWND gameWindow, DWORD gamePid) noexcept
    {
        if (!generation || generation != ProductionCaptureGeneration ||
            !gameWindow || !gamePid || !monitor || !productionSource || !OutRunVrFinalTest::Device || !OutRunVrFinalTest::Context)
            return false;

        D3D11_TEXTURE2D_DESC desc{};
        productionSource->GetDesc(&desc);
        if (desc.SampleDesc.Count != 1 ||
            (desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM &&
             desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT))
        {
            ++CaptureFailure;
            return false;
        }
        if (!EnsureSource(desc))
        {
            ++CaptureFailure;
            return false;
        }

        OutRunVrFinalTest::Context->CopyResource(Source, productionSource);
        GameWindow = gameWindow;
        CaptureGamePid = gamePid;
        TargetMonitor = monitor;
        OutputDesktop = outputDesktop;
        SdrWhiteScale = std::clamp(sdrWhiteScale, 0.25f, 8.f);
        LastProductionPresentQpc = lastPresentQpc;
        LastProductionPublishMs = GetTickCount64();
        HaveSource = true;
        ++ProductionPublishes;
        ++CaptureFresh;

        if (!CaptureInfoLogged)
        {
            CaptureInfoLogged = true;
            std::cerr << "[R19] production capture reuse ACTIVE source="
                      << SourceWidth << "x" << SourceHeight
                      << " fmt=" << static_cast<int>(SourceFormat)
                      << " qpc=" << LastProductionPresentQpc
                      << " duplicateOwner=StereoCompositor-only\n";
        }
        return true;
    }

    // Compatibility name retained for the R10/R13 call graph.  R19 never calls
    // DuplicateOutput*, AcquireNextFrame or ReleaseFrame here; it only consumes
    // the latest host-owned texture published by StereoCompositor::Capture().
    inline bool CaptureDesktop(DWORD /*timeoutMs*/)
    {
        if (!CapturePixelsCurrent(ProductionCaptureGeneration) || !Source || !SourceSrv || !LastProductionPublishMs)
            return false;
        if (GetTickCount64() - LastProductionPublishMs > PublishedSourceMaxAgeMs)
        {
            ++CaptureTimeout;
            return false;
        }
        return true;
    }

    inline bool CreateShaders()
    {
        if (Vs && Ps && Sampler && ConstantBuffer)
            return true;
        if (!OutRunVrFinalTest::Device)
            return false;

        // A previous partial creation attempt must not survive into a retry.
        // Keep the published shader bundle all-or-nothing so failed retries
        // cannot overwrite live COM pointers and leak the objects they owned.
        ReleaseCom(ConstantBuffer);
        ReleaseCom(Sampler);
        ReleaseCom(Ps);
        ReleaseCom(Vs);

        ID3DBlob* vsCode = nullptr;
        ID3DBlob* psCode = nullptr;
        ID3DBlob* errors = nullptr;
        HRESULT hr = D3DCompile(BlitShader, std::strlen(BlitShader), "OutRunR19Blit",
            nullptr, nullptr, "VSMain", "vs_5_0",
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3,
            0, &vsCode, &errors);
        ReleaseCom(errors);
        if (FAILED(hr) || !vsCode)
            return false;
        hr = D3DCompile(BlitShader, std::strlen(BlitShader), "OutRunR19Blit",
            nullptr, nullptr, "PSMain", "ps_5_0",
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3,
            0, &psCode, &errors);
        ReleaseCom(errors);
        if (FAILED(hr) || !psCode)
        {
            ReleaseCom(vsCode);
            return false;
        }

        ID3D11VertexShader* pendingVs = nullptr;
        ID3D11PixelShader* pendingPs = nullptr;
        ID3D11SamplerState* pendingSampler = nullptr;
        ID3D11Buffer* pendingConstantBuffer = nullptr;
        const auto rollbackPending = [&]() noexcept
        {
            ReleaseCom(pendingConstantBuffer);
            ReleaseCom(pendingSampler);
            ReleaseCom(pendingPs);
            ReleaseCom(pendingVs);
        };

        hr = OutRunVrFinalTest::Device->CreateVertexShader(vsCode->GetBufferPointer(),
            vsCode->GetBufferSize(), nullptr, &pendingVs);
        if (SUCCEEDED(hr))
            hr = OutRunVrFinalTest::Device->CreatePixelShader(psCode->GetBufferPointer(),
                psCode->GetBufferSize(), nullptr, &pendingPs);
        ReleaseCom(vsCode);
        ReleaseCom(psCode);
        if (FAILED(hr) || !pendingVs || !pendingPs)
        {
            rollbackPending();
            return false;
        }

        D3D11_SAMPLER_DESC sd{};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        if (FAILED(OutRunVrFinalTest::Device->CreateSamplerState(&sd, &pendingSampler)) ||
            !pendingSampler)
        {
            rollbackPending();
            return false;
        }

        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = sizeof(BlitParams);
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(OutRunVrFinalTest::Device->CreateBuffer(
                &bd, nullptr, &pendingConstantBuffer)) || !pendingConstantBuffer)
        {
            rollbackPending();
            return false;
        }

        Vs = pendingVs;
        Ps = pendingPs;
        Sampler = pendingSampler;
        ConstantBuffer = pendingConstantBuffer;
        return true;
    }

    inline bool GetGameUv(UvRect& uv)
    {
        if (!SourceWidth || !SourceHeight)
            return false;
        DWORD livePid = 0;
        // Never transplant a retained desktop crop onto a newly found HWND.
        if (!GameWindow || !GetWindowThreadProcessId(GameWindow, &livePid) ||
            livePid != CaptureGamePid ||
            MonitorFromWindow(GameWindow, MONITOR_DEFAULTTONULL) != TargetMonitor)
            return false;

        RECT client{};
        if (!GetClientRect(GameWindow, &client))
            return false;
        POINT tl{ client.left, client.top };
        POINT br{ client.right, client.bottom };
        if (!ClientToScreen(GameWindow, &tl) || !ClientToScreen(GameWindow, &br))
            return false;

        const long outputW = OutputDesktop.right - OutputDesktop.left;
        const long outputH = OutputDesktop.bottom - OutputDesktop.top;
        const long clientW = br.x - tl.x;
        const long clientH = br.y - tl.y;
        const bool nearFullDesktopSize =
            outputW > 0 && outputH > 0 &&
            clientW >= static_cast<long>(outputW * 0.90) &&
            clientH >= static_cast<long>(outputH * 0.90);
        const double outputMidX =
            0.5 * (double(OutputDesktop.left) + double(OutputDesktop.right));
        const double outputMidY =
            0.5 * (double(OutputDesktop.top) + double(OutputDesktop.bottom));
        const double clientMidX = 0.5 * (double(tl.x) + double(br.x));
        const double clientMidY = 0.5 * (double(tl.y) + double(br.y));
        const double centreDeltaX = std::fabs(clientMidX - outputMidX);
        const double centreDeltaY = std::fabs(clientMidY - outputMidY);
        const double centreToleranceX =
            std::max(2.0, std::fabs(double(outputW)) * 0.01);
        const double centreToleranceY =
            std::max(2.0, std::fabs(double(outputH)) * 0.01);
        const bool nearFullDesktopCentered =
            centreDeltaX <= centreToleranceX &&
            centreDeltaY <= centreToleranceY;
        // A near-full client that is materially offset must not silently
        // inherit the desktop midpoint as the SBS seam. Fall through to the
        // client-rect UV path so left/right slicing follows the actual game.
        const bool nearFullDesktop =
            nearFullDesktopSize && nearFullDesktopCentered;
        if (nearFullDesktopSize)
        {
            static std::uint64_t nearFullGeometryReceipts = 0;
            const auto hit = ++nearFullGeometryReceipts;
            if (hit <= 64 || (hit & (hit - 1)) == 0 ||
                !nearFullDesktopCentered)
                std::cerr << "[R19 TRACE] near-full-geometry hit=" << hit
                          << " acceptedWholeDesktop=" << (nearFullDesktop ? 1 : 0)
                          << " centered=" << (nearFullDesktopCentered ? 1 : 0)
                          << " centreDelta=" << centreDeltaX << "," << centreDeltaY
                          << " centreTolerance=" << centreToleranceX << ","
                          << centreToleranceY
                          << " outputMid=" << outputMidX << "," << outputMidY
                          << " clientMid=" << clientMidX << "," << clientMidY
                          << " clientSize=" << clientW << "x" << clientH
                          << " outputSize=" << outputW << "x" << outputH
                          << " evidence=SBS_SEAM_AUTHORITY_CHECK\n";
        }
        if (nearFullDesktop)
        {
            uv = { 0.f, 0.f, 1.f, 1.f };
            static std::uint64_t geometryReceipts = 0;
            const auto hit = ++geometryReceipts;
            if (hit <= 64 || (hit & (hit - 1)) == 0)
                std::cerr << "[R19 TRACE] game-uv hit=" << hit
                          << " branch=WHOLE_DESKTOP"
                          << " output=" << OutputDesktop.left << "," << OutputDesktop.top
                          << "-" << OutputDesktop.right << "," << OutputDesktop.bottom
                          << " client=" << tl.x << "," << tl.y
                          << "-" << br.x << "," << br.y
                          << " source=" << SourceWidth << "x" << SourceHeight
                          << " clientMidX=" << clientMidX
                          << " selectedSplitX="
                          << (double(OutputDesktop.left) + 0.5 * double(SourceWidth))
                          << " uv=0,0,1,1\n";
            return true;
        }

        const float l = static_cast<float>(tl.x - OutputDesktop.left) / static_cast<float>(SourceWidth);
        const float t = static_cast<float>(tl.y - OutputDesktop.top) / static_cast<float>(SourceHeight);
        const float r = static_cast<float>(br.x - OutputDesktop.left) / static_cast<float>(SourceWidth);
        const float b = static_cast<float>(br.y - OutputDesktop.top) / static_cast<float>(SourceHeight);
        uv.x = std::clamp(l, 0.f, 1.f);
        uv.y = std::clamp(t, 0.f, 1.f);
        const float rr = std::clamp(r, 0.f, 1.f);
        const float bb = std::clamp(b, 0.f, 1.f);
        uv.w = rr - uv.x;
        uv.h = bb - uv.y;
        const bool valid = uv.w > 0.01f && uv.h > 0.01f;
        static std::uint64_t clientGeometryReceipts = 0;
        const auto hit = ++clientGeometryReceipts;
        if (hit <= 64 || (hit & (hit - 1)) == 0)
            std::cerr << "[R19 TRACE] game-uv hit=" << hit
                      << " branch=CLIENT_RECT valid=" << (valid ? 1 : 0)
                      << " output=" << OutputDesktop.left << "," << OutputDesktop.top
                      << "-" << OutputDesktop.right << "," << OutputDesktop.bottom
                      << " client=" << tl.x << "," << tl.y
                      << "-" << br.x << "," << br.y
                      << " source=" << SourceWidth << "x" << SourceHeight
                      << " clientMidX=" << (0.5 * (double(tl.x) + double(br.x)))
                      << " selectedSplitUv=" << (uv.x + uv.w * 0.5f)
                      << " uv=" << uv.x << "," << uv.y << "," << uv.w << "," << uv.h
                      << "\n";
        return valid;
    }

    inline DXGI_FORMAT ChooseSwapchainFormat(XrSession session)
    {
        std::uint32_t count = 0;
        if (XR_FAILED(::xrEnumerateSwapchainFormats(session, 0, &count, nullptr)) || !count)
            return DXGI_FORMAT_UNKNOWN;
        std::vector<std::int64_t> formats(count);
        if (XR_FAILED(::xrEnumerateSwapchainFormats(session, count, &count, formats.data())))
            return DXGI_FORMAT_UNKNOWN;
        const DXGI_FORMAT preferred[]{
            DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
            DXGI_FORMAT_B8G8R8A8_UNORM_SRGB,
            DXGI_FORMAT_R8G8B8A8_UNORM,
            DXGI_FORMAT_B8G8R8A8_UNORM
        };
        for (const auto format : preferred)
            if (std::find(formats.begin(), formats.end(), static_cast<std::int64_t>(format)) != formats.end())
                return format;
        return DXGI_FORMAT_UNKNOWN;
    }

    inline bool EnsureSwapchain(Swapchain& swapchain, XrSession session,
        std::uint32_t width, std::uint32_t height, std::uint32_t arraySize)
    {
        if (swapchain.handle != XR_NULL_HANDLE && swapchain.width == width &&
            swapchain.height == height && swapchain.arraySize == arraySize &&
            !swapchain.images.empty() && !swapchain.acquireFaulted &&
            !swapchain.waitFaulted && !swapchain.releaseFaulted)
            return true;

        if (!swapchain.Destroy())
            return false;
        const DXGI_FORMAT format = ChooseSwapchainFormat(session);
        if (format == DXGI_FORMAT_UNKNOWN || !width || !height ||
            (arraySize != 1 && arraySize != 2))
            return false;

        XrSwapchainCreateInfo create{ XR_TYPE_SWAPCHAIN_CREATE_INFO };
        create.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT |
            XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        create.format = static_cast<std::int64_t>(format);
        create.sampleCount = 1;
        create.width = width;
        create.height = height;
        create.faceCount = 1;
        create.arraySize = arraySize;
        create.mipCount = 1;
        if (XR_FAILED(::xrCreateSwapchain(session, &create, &swapchain.handle)))
            return false;

        std::uint32_t imageCount = 0;
        if (XR_FAILED(::xrEnumerateSwapchainImages(swapchain.handle, 0, &imageCount, nullptr)) ||
            !imageCount)
        {
            swapchain.Destroy();
            return false;
        }
        swapchain.images.resize(imageCount);
        for (auto& image : swapchain.images)
            image = { XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR };
        if (XR_FAILED(::xrEnumerateSwapchainImages(swapchain.handle, imageCount, &imageCount,
            reinterpret_cast<XrSwapchainImageBaseHeader*>(swapchain.images.data()))))
        {
            swapchain.Destroy();
            return false;
        }

        swapchain.rtvs.resize(imageCount);
        for (std::uint32_t i = 0; i < imageCount; ++i)
        {
            for (std::uint32_t slice = 0; slice < arraySize; ++slice)
            {
                D3D11_RENDER_TARGET_VIEW_DESC rd{};
                rd.Format = format;
                if (arraySize == 2)
                {
                    rd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
                    rd.Texture2DArray.MipSlice = 0;
                    rd.Texture2DArray.FirstArraySlice = slice;
                    rd.Texture2DArray.ArraySize = 1;
                }
                else
                {
                    rd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
                    rd.Texture2D.MipSlice = 0;
                }
                if (FAILED(OutRunVrFinalTest::Device->CreateRenderTargetView(
                    swapchain.images[i].texture, &rd, &swapchain.rtvs[i][slice])))
                {
                    swapchain.Destroy();
                    return false;
                }
            }
        }

        std::uint64_t generation = ++NextSwapchainGeneration;
        if (generation == 0)
            generation = ++NextSwapchainGeneration;
        swapchain.generation = generation;
        swapchain.committedGeneration = 0;
        swapchain.width = width;
        swapchain.height = height;
        swapchain.arraySize = arraySize;
        swapchain.format = format;
        return true;
    }

    inline bool RenderTo(ID3D11RenderTargetView* rtv, std::uint32_t width,
        std::uint32_t height, const UvRect& uv, Swapchain* swapchainOwner = nullptr)
    {
        if (!rtv || !SourceSrv || !ConstantBuffer || !CreateShaders() ||
            !OutRunVrFinalTest::Context)
            return false;

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(OutRunVrFinalTest::Context->Map(ConstantBuffer, 0,
            D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
            return false;
        auto* params = static_cast<BlitParams*>(mapped.pData);
        params->uvScale[0] = uv.w;
        params->uvScale[1] = uv.h;
        params->uvOffset[0] = uv.x;
        params->uvOffset[1] = uv.y;
        params->sdrWhiteScale = SdrWhiteScale;
        params->sourceIsScRgb = SourceFormat == DXGI_FORMAT_R16G16B16A16_FLOAT ? 1.f : 0.f;
        params->padding[0] = params->padding[1] = 0.f;
        OutRunVrFinalTest::Context->Unmap(ConstantBuffer, 0);

        D3D11_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(width);
        viewport.Height = static_cast<float>(height);
        viewport.MaxDepth = 1.f;
        OutRunVrFinalTest::Context->RSSetViewports(1, &viewport);
        OutRunVrFinalTest::Context->OMSetRenderTargets(1, &rtv, nullptr);
        OutRunVrFinalTest::Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        OutRunVrFinalTest::Context->VSSetShader(Vs, nullptr, 0);
        OutRunVrFinalTest::Context->PSSetShader(Ps, nullptr, 0);
        OutRunVrFinalTest::Context->PSSetShaderResources(0, 1, &SourceSrv);
        OutRunVrFinalTest::Context->PSSetSamplers(0, 1, &Sampler);
        OutRunVrFinalTest::Context->PSSetConstantBuffers(0, 1, &ConstantBuffer);
        OutRunVrFinalTest::Context->Draw(3, 0);
        // Once Draw references an RTV from this swapchain, destruction must
        // prove GPU completion. Fresh/partially initialized swapchains that
        // never reach graphics work have no submitted work to drain.
        if (swapchainOwner)
            swapchainOwner->NoteGpuWorkSubmitted();
        ID3D11ShaderResourceView* nullSrv = nullptr;
        OutRunVrFinalTest::Context->PSSetShaderResources(0, 1, &nullSrv);
        ID3D11RenderTargetView* nullRtv = nullptr;
        OutRunVrFinalTest::Context->OMSetRenderTargets(1, &nullRtv, nullptr);
        return true;
    }

    inline bool Acquire(Swapchain& swapchain, std::uint32_t& image)
    {
        if (swapchain.acquireFaulted || swapchain.waitFaulted ||
            swapchain.releaseFaulted)
            return false;

        if (!swapchain.acquired)
        {
            XrSwapchainImageAcquireInfo acquire{ XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO };
            const XrResult acquireResult = ::xrAcquireSwapchainImage(
                swapchain.handle, &acquire, &swapchain.acquiredImage);
            if (XR_FAILED(acquireResult))
            {
                // A hard acquire failure has no useful same-call retry contract.
                // Fail this swapchain closed so the next EnsureSwapchain call
                // resolves ownership through transactional Destroy/recreate.
                swapchain.acquireFaulted = true;
                return false;
            }
            swapchain.acquired = true;
            swapchain.waited = false;
            swapchain.visibleCacheOwned = false;
            if (acquireResult != XR_SUCCESS)
            {
                swapchain.committedGeneration = 0;
                swapchain.acquireFaulted = true;
                return false;
            }
        }
        image = swapchain.acquiredImage;
        if (swapchain.waited)
            return true;

        XrSwapchainImageWaitInfo wait{ XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO };
        wait.timeout = SwapchainImageWaitBudgetNs;
        const XrResult result = ::xrWaitSwapchainImage(swapchain.handle, &wait);
        if (result == XR_TIMEOUT_EXPIRED)
        {
            // Preserve the acquired oldest image and retry it on a later frame.
            // OpenXR requires the next wait to target this same image after timeout.
            return false;
        }
        if (XR_FAILED(result))
        {
            // Only XR_TIMEOUT_EXPIRED has an explicit same-image retry contract.
            // Keep local ownership intact, but fail this swapchain closed so the
            // next EnsureSwapchain call tears it down/recreates it instead of
            // repeatedly issuing a failed wait every host frame.
            swapchain.waitFaulted = true;
            return false;
        }
        swapchain.waited = true;
        if (result != XR_SUCCESS)
        {
            swapchain.committedGeneration = 0;
            swapchain.waitFaulted = true;
            return false;
        }
        return true;
    }

    inline bool Release(Swapchain& swapchain, bool contentComplete)
    {
        if (!swapchain.acquired || !swapchain.waited)
            return false;
        XrSwapchainImageReleaseInfo release{ XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO };
        swapchain.capturedPixelGeneration = 0;
        const XrResult result = ::xrReleaseSwapchainImage(swapchain.handle, &release);
        if (XR_SUCCEEDED(result))
        {
            swapchain.acquired = false;
            swapchain.waited = false;
            swapchain.acquiredImage = 0;
            // A generation is reusable as cached-visible evidence only when
            // the image content completed before the successful release.
            // Releasing an invalid/partially rendered image must revoke any
            // earlier proof from the same swapchain generation.
            if (result == XR_SUCCESS)
            {
                swapchain.committedGeneration =
                    contentComplete ? swapchain.generation : 0;
                return true;
            }
            // Simulated success relinquishes the image, but cannot certify
            // pixels for reuse. Fault this handle just as for a hard error.
        }

        // A hard release failure also invalidates cached-visible proof for this
        // generation: the runtime did not accept the current image transition.
        swapchain.committedGeneration = 0;
        // Do not render into/release the same waited image again after a hard
        // release failure. Preserve local ownership for transactional teardown,
        // then force the next EnsureSwapchain call through Destroy/recreate.
        swapchain.releaseFaulted = true;
        return false;
    }

    inline bool FrameComplete(const OutRunVR::SharedRenderFrameState& frame)
    {
        constexpr std::uint32_t need = OutRunVR::RenderFrameStereoComplete |
            OutRunVR::RenderFrameWorldStereo | OutRunVR::RenderFrameDrawDuplicated |
            OutRunVR::RenderFrameEffectivePoseValid;
        return frame.state == OutRunVR::StereoSbsActive && frame.frameId &&
            frame.sourcePoseSequence &&
            (frame.flags & OutRunVR::RenderFramePresentInFlight) == 0 &&
            (frame.flags & need) == need;
    }

    inline void UpdateStereoFrameCache()
    {
        OutRunVR::SharedRenderFrameState frame{};
        std::uint32_t publish = 0;
        if (!OutRunVrFinalTest::ReadLatestFrame(frame, publish))
            return;

        // A host OpenXR session may survive a fast game-process restart. As soon
        // as the new producer publishes any Frame.v2 identity, stop treating the
        // prior run's last complete stereo frame as current gameplay, even when
        // the new frame is not complete yet.
        if (!FrameRunIdentityValid(frame))
        {
            InvalidateStereoFrameCache();
            return;
        }
        if (LastStereoFrameValid && !SameProducerRun(frame, LastStereoFrame))
            InvalidateStereoFrameCache();

        if (!FrameComplete(frame))
            return;

        if (!LastStereoFrameValid || frame.frameId != LastStereoFrame.frameId ||
            frame.presentQpc != LastStereoFrame.presentQpc)
            LastStereoFrameMs = GetTickCount64();
        LastStereoFrame = frame;
        LastStereoFrameValid = true;
    }

    inline bool PublishedSourceMatches(const OutRunVR::SharedRenderFrameState& frame)
    {
        const bool qpcOk = LastProductionPresentQpc > 0 && frame.presentQpc > 0 &&
            LastProductionPresentQpc >= frame.presentQpc;
        const bool ageOk = LastProductionPublishMs != 0 &&
            GetTickCount64() - LastProductionPublishMs <= PublishedSourceMaxAgeMs;
        static std::uint64_t sourceMatchReceipts = 0;
        const auto sourceMatchHit = ++sourceMatchReceipts;
        const auto nowMs = GetTickCount64();
        const ULONGLONG sourceAgeMs = LastProductionPublishMs
            ? nowMs - LastProductionPublishMs : 0;
        const ULONGLONG frameObservedAgeMs = LastStereoFrameMs
            ? nowMs - LastStereoFrameMs : 0;
        if (sourceMatchHit <= 64 ||
            (sourceMatchHit & (sourceMatchHit - 1)) == 0 ||
            !qpcOk || !ageOk)
        {
            LARGE_INTEGER qpcFreq{};
            QueryPerformanceFrequency(&qpcFreq);
            std::cerr << "[R19 TRACE] source-match hit=" << sourceMatchHit
                      << " accepted=" << ((qpcOk && ageOk) ? 1 : 0)
                      << " frameId=" << frame.frameId
                      << " sourcePoseSequence=" << frame.sourcePoseSequence
                      << " captureQpc=" << LastProductionPresentQpc
                      << " framePresentQpc=" << frame.presentQpc
                      << " qpcDelta=" << (LastProductionPresentQpc - frame.presentQpc)
                      << " qpcFreq=" << qpcFreq.QuadPart
                      << " sourceAgeMs=" << sourceAgeMs
                      << " frameObservedAgeMs=" << frameObservedAgeMs
                      << " qpcOk=" << (qpcOk ? 1 : 0)
                      << " ageOk=" << (ageOk ? 1 : 0) << "\n";
        }
        if (qpcOk && ageOk)
            return true;
        ++SourceQpcRejects;
        if (!FirstQpcRejectLogged)
        {
            FirstQpcRejectLogged = true;
            std::cerr << "[R19] published source rejected: captureQpc="
                      << LastProductionPresentQpc << " framePresentQpc=" << frame.presentQpc
                      << " ageMs=" << (LastProductionPublishMs ?
                          GetTickCount64() - LastProductionPublishMs : 0)
                      << " (fallback requires production capture at/after game present)\n";
        }
        return false;
    }

    inline bool RenderProjectionOverride(XrSession session,
        const XrFrameEndInfo* endInfo, XrCompositionLayerProjection& projectionLayer,
        std::array<XrCompositionLayerProjectionView, 2>& views)
    {
        ++ProjectionAttempts;
        UpdateStereoFrameCache();
        if (!LastStereoFrameValid || GetTickCount64() - LastStereoFrameMs > 500)
            return false;
        if (!CaptureDesktop(0) || !HaveSource || !SourceSrv ||
            !PublishedSourceMatches(LastStereoFrame) || !CreateShaders())
            return false;

        const XrCompositionLayerProjection* incoming = nullptr;
        if (endInfo && endInfo->layerCount > 0 && endInfo->layers &&
            endInfo->layers[0] &&
            endInfo->layers[0]->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION)
        {
            incoming = reinterpret_cast<const XrCompositionLayerProjection*>(endInfo->layers[0]);
            ++MainProjectionSeen;
        }

        std::uint32_t width = 1600;
        std::uint32_t height = 1600;
        if (incoming && incoming->viewCount >= 2 && incoming->views)
        {
            // Both OpenXR array slices share one allocation extent. Derive it
            // from BOTH views: a larger right eye must never be cropped by a
            // left-eye-only fallback swapchain.
            const auto left = incoming->views[0].subImage.imageRect.extent;
            const auto right = incoming->views[1].subImage.imageRect.extent;
            const auto common = OutRunVrFallbackProjectionExtent::Resolve(
                left.width, left.height, right.width, right.height);
            if (!common.Valid())
                return false;
            width = common.width;
            height = common.height;
        }
        if (!EnsureSwapchain(Projection, session, width, height, 2))
            return false;

        UvRect whole{};
        if (!GetGameUv(whole))
            return false;
        const UvRect eyeUv[2]{
            { whole.x, whole.y, whole.w * 0.5f, whole.h },
            { whole.x + whole.w * 0.5f, whole.y, whole.w * 0.5f, whole.h }
        };
        static std::uint64_t projectionUvReceipts = 0;
        const auto uvHit = ++projectionUvReceipts;
        std::cerr << "[R19 TRACE] projection-uv hit=" << uvHit
                      << " frameId=" << LastStereoFrame.frameId
                      << " sourcePoseSequence=" << LastStereoFrame.sourcePoseSequence
                      << " incomingProjection=" << (incoming ? 1 : 0)
                      << " captureQpc=" << LastProductionPresentQpc
                      << " framePresentQpc=" << LastStereoFrame.presentQpc
                      << " whole=" << whole.x << "," << whole.y << ","
                      << whole.w << "," << whole.h
                      << " leftUv=" << eyeUv[0].x << "," << eyeUv[0].y << ","
                      << eyeUv[0].w << "," << eyeUv[0].h
                      << " rightUv=" << eyeUv[1].x << "," << eyeUv[1].y << ","
                      << eyeUv[1].w << "," << eyeUv[1].h
                      << " target=" << Projection.width << "x" << Projection.height
                      << "\n";

        std::uint32_t image = 0;
        if (!Acquire(Projection, image))
            return false;
        if (image >= Projection.rtvs.size())
        {
            Release(Projection, false);
            return false;
        }
        const bool leftBlitOk = RenderTo(
            Projection.rtvs[image][0], Projection.width,
            Projection.height, eyeUv[0], &Projection);
        const bool rightBlitOk = RenderTo(
            Projection.rtvs[image][1], Projection.width,
            Projection.height, eyeUv[1], &Projection);
        const bool ok = leftBlitOk && rightBlitOk;
        const bool released = Release(Projection, ok);
        static std::uint64_t projectionFrameResults = 0;
        const auto resultHit = ++projectionFrameResults;
        std::cerr << "[R19 TRACE] frame-result hit=" << resultHit
                      << " frameId=" << LastStereoFrame.frameId
                      << " sourcePoseSequence=" << LastStereoFrame.sourcePoseSequence
                      << " image=" << image
                      << " leftBlit=" << (leftBlitOk ? 1 : 0)
                      << " rightBlit=" << (rightBlitOk ? 1 : 0)
                      << " released=" << (released ? 1 : 0)
                      << " captureQpc=" << LastProductionPresentQpc
                      << " framePresentQpc=" << LastStereoFrame.presentQpc
                      << " target=" << Projection.width << "x" << Projection.height
                      << " evidence=POST_BOTH_RENDERTO_PRE_XREND_FRAME"
                      << "\n";
        if (!ok || !released)
            return false;
        Projection.capturedPixelGeneration = ProductionCaptureGeneration;

        for (int eye = 0; eye < 2; ++eye)
        {
            views[eye] = { XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW };
            if (incoming && incoming->viewCount >= 2 && incoming->views)
            {
                views[eye].pose = incoming->views[eye].pose;
                views[eye].fov = incoming->views[eye].fov;
            }
            else
            {
                views[eye].pose.orientation = {
                    LastStereoFrame.eye[eye].orientation[0],
                    LastStereoFrame.eye[eye].orientation[1],
                    LastStereoFrame.eye[eye].orientation[2],
                    LastStereoFrame.eye[eye].orientation[3]
                };
                views[eye].pose.position = {
                    LastStereoFrame.eye[eye].position[0],
                    LastStereoFrame.eye[eye].position[1],
                    LastStereoFrame.eye[eye].position[2]
                };
                views[eye].fov = {
                    LastStereoFrame.eye[eye].fov.angleLeft,
                    LastStereoFrame.eye[eye].fov.angleRight,
                    LastStereoFrame.eye[eye].fov.angleUp,
                    LastStereoFrame.eye[eye].fov.angleDown
                };
            }
            views[eye].subImage.swapchain = Projection.handle;
            views[eye].subImage.imageRect.offset = { 0, 0 };
            views[eye].subImage.imageRect.extent = {
                static_cast<std::int32_t>(Projection.width),
                static_cast<std::int32_t>(Projection.height)
            };
            views[eye].subImage.imageArrayIndex = eye;
        }

        static std::uint64_t poseJoinReceipts = 0;
        const auto poseJoinHit = ++poseJoinReceipts;
        {
            for (int eye = 0; eye < 2; ++eye)
            {
                const bool usedIncoming =
                    incoming && incoming->viewCount >= 2 && incoming->views;
                const auto& sourceEye = LastStereoFrame.eye[eye];
                const auto& outView = views[eye];
                const XrPosef* incomingPose = usedIncoming
                    ? &incoming->views[eye].pose : nullptr;
                const XrFovf* incomingFov = usedIncoming
                    ? &incoming->views[eye].fov : nullptr;
                float positionDeltaMax = 0.f;
                float orientationDelta = 0.f;
                float fovDeltaMax = 0.f;
                if (incomingPose && incomingFov)
                {
                    positionDeltaMax = std::max({
                        std::fabs(incomingPose->position.x - sourceEye.position[0]),
                        std::fabs(incomingPose->position.y - sourceEye.position[1]),
                        std::fabs(incomingPose->position.z - sourceEye.position[2]) });
                    const float orientationDotAbs = std::fabs(
                        incomingPose->orientation.x * sourceEye.orientation[0] +
                        incomingPose->orientation.y * sourceEye.orientation[1] +
                        incomingPose->orientation.z * sourceEye.orientation[2] +
                        incomingPose->orientation.w * sourceEye.orientation[3]);
                    orientationDelta =
                        1.f - std::min(1.f, orientationDotAbs);
                    fovDeltaMax = std::max({
                        std::fabs(incomingFov->angleLeft - sourceEye.fov.angleLeft),
                        std::fabs(incomingFov->angleRight - sourceEye.fov.angleRight),
                        std::fabs(incomingFov->angleUp - sourceEye.fov.angleUp),
                        std::fabs(incomingFov->angleDown - sourceEye.fov.angleDown) });
                }
                const bool sourceIncomingMismatch =
                    usedIncoming &&
                    (positionDeltaMax > 0.0005f ||
                     orientationDelta > 0.00001f ||
                     fovDeltaMax > 0.0005f);
                std::cerr
                    << "[R19 TRACE] pose-fov-join hit=" << poseJoinHit
                    << " eye=" << eye
                    << " frameId=" << LastStereoFrame.frameId
                    << " sourcePoseSequence=" << LastStereoFrame.sourcePoseSequence
                    << " poseAuthority=" << (usedIncoming ? "INCOMING_A" : "SOURCE_B")
                    << " sourceIncomingMismatch=" << (sourceIncomingMismatch ? 1 : 0)
                    << " positionDeltaMax=" << positionDeltaMax
                    << " orientationOneMinusAbsDot=" << orientationDelta
                    << " fovDeltaMax=" << fovDeltaMax
                    << " sourcePos="
                    << sourceEye.position[0] << "," << sourceEye.position[1] << ","
                    << sourceEye.position[2]
                    << " sourceOri="
                    << sourceEye.orientation[0] << "," << sourceEye.orientation[1] << ","
                    << sourceEye.orientation[2] << "," << sourceEye.orientation[3]
                    << " sourceFov="
                    << sourceEye.fov.angleLeft << "," << sourceEye.fov.angleRight << ","
                    << sourceEye.fov.angleUp << "," << sourceEye.fov.angleDown;
                if (incomingPose && incomingFov)
                    std::cerr
                        << " incomingPos="
                        << incomingPose->position.x << "," << incomingPose->position.y << ","
                        << incomingPose->position.z
                        << " incomingOri="
                        << incomingPose->orientation.x << "," << incomingPose->orientation.y << ","
                        << incomingPose->orientation.z << "," << incomingPose->orientation.w
                        << " incomingFov="
                        << incomingFov->angleLeft << "," << incomingFov->angleRight << ","
                        << incomingFov->angleUp << "," << incomingFov->angleDown;
                else
                    std::cerr << " incoming=NONE";
                std::cerr
                    << " outgoingPos="
                    << outView.pose.position.x << "," << outView.pose.position.y << ","
                    << outView.pose.position.z
                    << " outgoingOri="
                    << outView.pose.orientation.x << "," << outView.pose.orientation.y << ","
                    << outView.pose.orientation.z << "," << outView.pose.orientation.w
                    << " outgoingFov="
                    << outView.fov.angleLeft << "," << outView.fov.angleRight << ","
                    << outView.fov.angleUp << "," << outView.fov.angleDown
                    << " swapchain=0x" << std::hex
                    << reinterpret_cast<std::uintptr_t>(outView.subImage.swapchain)
                    << std::dec
                    << " slice=" << outView.subImage.imageArrayIndex
                    << " evidence=R19_OUTGOING_VIEW_PRE_XREND_FRAME\n";
            }
        }

        projectionLayer = { XR_TYPE_COMPOSITION_LAYER_PROJECTION };
        projectionLayer.space = incoming && incoming->space != XR_NULL_HANDLE
            ? incoming->space : OutRunVrFinalTest::LocalSpace;
        projectionLayer.viewCount = 2;
        projectionLayer.views = views.data();
        ++ProjectionSuccess;
        if (!ProjectionLogged)
        {
            ProjectionLogged = true;
            std::cerr << "[R19] GAME projection fallback ACTIVE productionSource="
                      << SourceWidth << "x" << SourceHeight
                      << " eyeSwapchain=" << Projection.width << "x" << Projection.height
                      << " captureQpc=" << LastProductionPresentQpc
                      << " framePresentQpc=" << LastStereoFrame.presentQpc << "\n";
        }
        return true;
    }

    inline bool EnsureViewSpace(XrSession session)
    {
        if (ViewSpace != XR_NULL_HANDLE)
            return true;
        XrReferenceSpaceCreateInfo info{ XR_TYPE_REFERENCE_SPACE_CREATE_INFO };
        info.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
        info.poseInReferenceSpace.orientation.w = 1.f;
        return XR_SUCCEEDED(OutRunVrFinalTest::CreateReferenceSpace(session, &info, &ViewSpace));
    }

    inline bool RenderTheaterOverride(XrSession session, XrCompositionLayerQuad& quad)
    {
        ++TheaterAttempts;
        if (!CaptureDesktop(0) || !HaveSource || !SourceSrv ||
            !CreateShaders() || !EnsureViewSpace(session))
            return false;

        UvRect whole{};
        if (!GetGameUv(whole))
            return false;

        // This override is reached from an SBS capture path. A theater quad is
        // visible to both eyes, so showing the complete game UV would expose
        // left+right side-by-side as a flat panel in the HMD. Recovery theater
        // is intentionally mono: show only the left-eye half until projection
        // stereo is valid again.
        UvRect theaterUv = whole;
        theaterUv.w *= 0.5f;
        if (theaterUv.w <= 0.0f)
            return false;

        if (!EnsureSwapchain(Theater, session, 1920, 1080, 1))
            return false;

        std::uint32_t image = 0;
        if (!Acquire(Theater, image))
            return false;
        if (image >= Theater.rtvs.size())
        {
            Release(Theater, false);
            return false;
        }
        const bool ok = RenderTo(Theater.rtvs[image][0], Theater.width,
            Theater.height, theaterUv, &Theater);
        const bool released = Release(Theater, ok);
        if (!ok || !released)
            return false;
        Theater.capturedPixelGeneration = ProductionCaptureGeneration;

        quad = { XR_TYPE_COMPOSITION_LAYER_QUAD };
        quad.space = ViewSpace;
        quad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
        quad.pose.orientation.w = 1.f;
        quad.pose.position.z = -1.5f;
        quad.subImage.swapchain = Theater.handle;
        quad.subImage.imageRect.offset = { 0, 0 };
        quad.subImage.imageRect.extent = {
            static_cast<std::int32_t>(Theater.width),
            static_cast<std::int32_t>(Theater.height)
        };
        quad.subImage.imageArrayIndex = 0;
        const float aspect = theaterUv.h > 0.f
            ? (theaterUv.w * SourceWidth) /
                (theaterUv.h * SourceHeight)
            : (16.f / 9.f);
        quad.size.width = 2.f;
        quad.size.height = 2.f / std::max(0.5f, aspect);
        ++TheaterSuccess;
        if (!TheaterLogged)
        {
            TheaterLogged = true;
            std::cerr << "[R19] MENU theater fallback ACTIVE left-eye-only source="
                      << SourceWidth << "x" << SourceHeight << "\n";
        }
        return true;
    }

    inline void MaybeLogSummary()
    {
        const ULONGLONG now = GetTickCount64();
        if (now - LastSummaryMs < 5000)
            return;
        LastSummaryMs = now;
        std::cerr << "[R19] summary build=" << BuildId
                  << " end=" << EndFrames
                  << " capture[published=" << ProductionPublishes
                  << ",fresh=" << CaptureFresh << ",stale=" << CaptureTimeout
                  << ",fail=" << CaptureFailure << ",qpcReject=" << SourceQpcRejects << "]"
                  << " projection[try=" << ProjectionAttempts << ",ok=" << ProjectionSuccess
                  << ",mainSeen=" << MainProjectionSeen << "]"
                  << " theater[try=" << TheaterAttempts << ",ok=" << TheaterSuccess
                  << ",mainSeen=" << MainQuadSeen << "]"
                  << " source=" << SourceWidth << "x" << SourceHeight
                  << " fmt=" << static_cast<int>(SourceFormat)
                  << " captureQpc=" << LastProductionPresentQpc
                  << " frame=" << (LastStereoFrameValid ? LastStereoFrame.frameId : 0)
                  << "\n";
    }

    inline XrResult XRAPI_CALL EndFrame(XrSession session, const XrFrameEndInfo* endInfo)
    {
        ++EndFrames;
        if (!Enabled() || !endInfo || !OutRunVrFinalTest::Device ||
            !OutRunVrFinalTest::Context)
        {
            const XrResult result =
                OutRunVrFinalTest::EndFrame(session, endInfo);
            RecordEndFrameReceipt(
                false, false, 0, 0,
                endInfo ? endInfo->layerCount : 0, result);
            return result;
        }

        UpdateStereoFrameCache();
        const bool gameplay = LastStereoFrameValid &&
            GetTickCount64() - LastStereoFrameMs <= 500;

        XrFrameEndInfo patched = *endInfo;
        const XrCompositionLayerBaseHeader* layerPtr = nullptr;
        XrCompositionLayerProjection projection{};
        std::array<XrCompositionLayerProjectionView, 2> views{};
        XrCompositionLayerQuad quad{};
        bool replaced = false;
        bool replacementProjection = false;
        std::uint32_t replacementFrameId = 0;
        std::uint32_t replacementPoseSequence = 0;

        if (gameplay)
        {
            if (RenderProjectionOverride(session, endInfo, projection, views))
            {
                layerPtr = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&projection);
                patched.layerCount = 1;
                patched.layers = &layerPtr;
                replaced = true;
                replacementProjection = true;
                replacementFrameId = LastStereoFrame.frameId;
                replacementPoseSequence = LastStereoFrame.sourcePoseSequence;
            }
        }
        else
        {
            if (endInfo->layerCount > 0 && endInfo->layers && endInfo->layers[0] &&
                endInfo->layers[0]->type == XR_TYPE_COMPOSITION_LAYER_QUAD)
                ++MainQuadSeen;
            if (RenderTheaterOverride(session, quad))
            {
                layerPtr = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&quad);
                patched.layerCount = 1;
                patched.layers = &layerPtr;
                replaced = true;
            }
        }

        MaybeLogSummary();
        const XrFrameEndInfo* submittedInfo = replaced ? &patched : endInfo;
        const XrResult result =
            OutRunVrFinalTest::EndFrame(session, submittedInfo);
        RecordEndFrameReceipt(
            replaced, replacementProjection,
            replacementFrameId, replacementPoseSequence,
            submittedInfo ? submittedInfo->layerCount : 0, result);
        static std::uint64_t endFrameResults = 0;
        const auto endHit = ++endFrameResults;
        if (endHit <= 64 || (endHit & (endHit - 1)) == 0 || XR_FAILED(result))
            std::cerr << "[R19 TRACE] endframe-result hit=" << endHit
                      << " replaced=" << (replaced ? 1 : 0)
                      << " projection=" << (replacementProjection ? 1 : 0)
                      << " frameId=" << replacementFrameId
                      << " sourcePoseSequence=" << replacementPoseSequence
                      << " layerCount="
                      << (submittedInfo ? submittedInfo->layerCount : 0)
                      << " xrResult=" << static_cast<long long>(result)
                      << " captureQpc=" << LastProductionPresentQpc
                      << " framePresentQpc="
                      << (LastStereoFrameValid ? LastStereoFrame.presentQpc : 0)
                      << " receiptSerial=" << LastEndFrameReceiptSerial
                      << " evidence=POST_XREND_FRAME"
                      << "\n";
        return result;
    }

    inline XrResult XRAPI_CALL DestroySession(XrSession session)
    {
        const bool projectionGpuReady =
            Projection.PrepareForParentSessionDestroy();
        const bool theaterGpuReady =
            Theater.PrepareForParentSessionDestroy();
        if ((!projectionGpuReady || !theaterGpuReady) &&
            !FirstSwapchainGpuDrainFailureLogged)
        {
            FirstSwapchainGpuDrainFailureLogged = true;
            std::cerr
                << "[R19] parent-session teardown proceeding with child GPU completion unproven; local ownership retained unless xrDestroySession succeeds\n";
        }

        const XrResult result = OutRunVrFinalTest::DestroySession(session);
        if (XR_SUCCEEDED(result))
        {
            // xrDestroySession destroys child swapchains/spaces. Only after the
            // parent succeeds may local ownership be forgotten; on failure the
            // complete state remains available for a later retry.
            Projection.ForgetAfterParentSessionDestroy();
            Theater.ForgetAfterParentSessionDestroy();
            ViewSpace = XR_NULL_HANDLE;
            ResetCapture();
            ReleaseCom(ConstantBuffer);
            ReleaseCom(Sampler);
            ReleaseCom(Ps);
            ReleaseCom(Vs);
            InvalidateStereoFrameCache();
        }
        return result;
    }
}

#define xrEndFrame OutRunVrSbsCaptureOverride::EndFrame
#define xrDestroySession OutRunVrSbsCaptureOverride::DestroySession
