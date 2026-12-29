// R23 host entry point.
//
// Reuse the validated host implementation types, but replace the frame loop so
// a candidate capture/direct source is never made presentation-authoritative
// until the surrounding Frame.v2 metadata has been re-read and proven stable.
// Pixel diagnostics use reusable non-blocking staging resources and independently
// probe source, left/right projection output, and theater output.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_D3D11
#include <Windows.h>
#include <TlHelp32.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_5.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <fstream>
#include <filesystem>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <unordered_map>
#include <vector>
#include "vr_shared.hpp"
#include "stereo_shader.hpp"
#include "runtime/r23_verified_bundle.hpp"
#include "runtime/desktop_capture_reuse.hpp"
#include "runtime/desktop_capture_descriptor_cache.hpp"
#include "runtime/direct_hold_frame_reuse.hpp"
#include "runtime/direct_ring_latest.hpp"
#include "runtime/direct_ring_skip_ack.hpp"
#include "runtime/direct_run_epoch.hpp"
#include "runtime/theater_capture_reuse.hpp"
#include "runtime/menu_projection_slice_copy.hpp"
#include "runtime/menu_content_aspect.hpp"
#include "runtime/recenter_generation.hpp"
#include "runtime/startup_menu_quad.hpp"
#include "runtime/cadence_presented_wait.hpp"
#include "runtime/cadence_schedule.hpp"
#include "vr/ipc/cadence_v1.hpp"
#include "vr/ipc/frame_pacing_diagnostics.hpp"

#ifndef OUTRUN_VR_BUILD_SHA
#define OUTRUN_VR_BUILD_SHA "unknown"
#endif

// main.cpp keeps compositor implementation details private. R23 is an overlay
// TU over that exact implementation and needs access only to stage/commit
// candidate resources without duplicating the whole compositor. All headers are
// already included above, so this visibility override is confined to the class
// definitions in main.cpp and does not leak into STL/Windows headers.
#define private public
#define protected public
#define main OutRunVrLegacyMainR23
#include "main.cpp"
#undef main
#undef protected
#undef private
#include "runtime/theater_center.hpp"

namespace
{
    // Independent of normal Release logging; writes only during field captures.
    struct R23FieldHostLog
    {
        std::ofstream sink;
        static constexpr unsigned EventLimit = 512;
        unsigned rows = 0;
        unsigned rowLimit = EventLimit - 1;
        bool hadPrimaryMenu = false;
        bool sampleSeen = false;
        ULONGLONG nextPoseBaselineMs = 0;
        unsigned poseBaselineRows = 0;
        std::array<std::uint64_t, 9> sampleKey{};
        // First gameplay request through initial XR handoff. Preserve the
        // ordinary 512-row pose/event budget; keep the independent cap even
        // if a menu or cached frame interrupts the first race.
        unsigned startHandoffRows=0;
        template<class... T>
        void StartHandoff(bool gameplay,const T&... values) noexcept
        {
            if(!*this || (!gameplay && !startHandoffRows) || startHandoffRows>=384u)return;
            try {
                sink << GetTickCount64() << "\tsky_handoff";
                ((sink << '\t' << values), ...);
                sink << '\n';
                if(++startHandoffRows%8u==0u)sink.flush();
            } catch(...) { startHandoffRows=384u; }
        }
        // Whole-race sky receipt. Independent of both START/pose budgets.
        // Only a successful serial advance may claim the frame/layer; the
        // exported LastSubmitted values can otherwise still name an older one.
        unsigned skyReceiptRows=0, skyTail=0;
        bool SkySinkReady() const noexcept { return sink.is_open() && sink.good(); }
        static bool FreshSkyReceipt(bool visible,bool validReceipt,bool layer,
            bool freshProjection,bool cachedProjection,std::uint32_t newDirectId,
            std::uint32_t submittedId,bool directSource) noexcept
        {
            return visible && validReceipt && layer && freshProjection &&
                !cachedProjection && newDirectId && newDirectId==submittedId && directSource;
        }
        void SkyReceipt(std::uint32_t mode,bool gameplay,std::uint64_t predicted,
            std::uint64_t hostSequence,unsigned shouldRender,bool receipt,
            std::uint32_t id,std::uint32_t kind,bool layer,const char* route,int result,
            bool freshDirect,bool reusedPixels) noexcept
        {
            constexpr unsigned MaxRows=54000, Tail=96;
            if(skyReceiptRows>=MaxRows || !SkySinkReady())return;
            const bool inRace=gameplay || (mode>=13u && mode<=16u) ||
                (mode>=19u && mode<=21u);
            if(inRace)skyTail=Tail;
            else if(!skyTail)return;
            else --skyTail;
            try {
                sink << GetTickCount64() << "\tsky_receipt_v2\t" << mode << '\t'
                     << predicted << '\t' << hostSequence << '\t' << shouldRender << '\t'
                     << receipt << '\t' << (receipt?id:0u) << '\t'
                     << (receipt?kind:0u) << '\t' << (receipt&&layer) << '\t'
                     << route << '\t' << result << '\t' << freshDirect << '\t' << reusedPixels << '\n';
                if(++skyReceiptRows%32u==0u || !skyTail || skyReceiptRows==MaxRows)sink.flush();
            } catch(...) { skyReceiptRows=MaxRows; }
        }
        R23FieldHostLog() noexcept
        {
            try
            {
                wchar_t enabled[2]{};
                if (GetEnvironmentVariableW(L"OUTRUN_VR_FIELD_DIAG", enabled, 2) != 1 ||
                    enabled[0] != L'1') return;
                wchar_t directory[4096]{};
                const auto n = GetEnvironmentVariableW(L"OUTRUN_VR_FIELD_DIAG_DIR", directory, 4096);
                if (n == 0 || n >= 4096) return;
                const std::filesystem::path root(directory);
                if (!root.is_absolute()) return;
                sink.open(root / L"field-host.log", std::ios::out | std::ios::app);
                Row("start", OUTRUN_VR_BUILD_SHA);
            }
            catch (...) {} // A logging failure never stops rendering.
        }
        // Keep the last event slot for a late, committed automatic return.
        // The first boot card and a manual recenter may establish a prior
        // menu but never unlock the slot. A provisional plane cannot do either.
        void NotePrimaryMenu(bool automatic, bool returning) noexcept
        {
            if (!SkySinkReady()) return;
            if (automatic && (returning || hadPrimaryMenu) && rows == EventLimit - 1)
                rowLimit = EventLimit;
            hadPrimaryMenu = true;
        }
        explicit operator bool() const noexcept { return SkySinkReady() && rows < rowLimit; }
        template <typename... T> void Row(const char* event, const T&... values) noexcept
        {
            if (!*this) return;
            try
            {
                sink << GetTickCount64() << '\t' << event;
                ((sink << '\t' << values), ...);
                sink << '\n';
                ++rows;
                // Mark ordinary budget exhaustion once, even if no return follows.
                if (rows == EventLimit - 1) sink << GetTickCount64() << "\trow_limit\n";
                sink.flush();
            }
            catch (...) { rows = EventLimit; }
        }
    };

    float R23ConfiguredMenuScale = 1.0f;

    float ReadMenuScaleOverride(const wchar_t* path, float fallback) noexcept
    {
        wchar_t text[64]{};
        GetPrivateProfileStringW(L"VR", L"MenuScale", L"", text,
            static_cast<DWORD>(std::size(text)), path);
        if (!text[0]) return fallback;
        wchar_t* end = nullptr;
        const float value = std::wcstof(text, &end);
        // Match the game setting range. Never let NaN/garbage config
        // produce an empty menu or invalidate the two-eye projection.
        if (end == text || !end || *end != L'\0' ||
            !std::isfinite(value) || value < 0.50f || value > 1.0f)
            return fallback;
        return value;
    }

    // Read the GAME process's UI settings, not the x64 host's working
    // directory. The game can live in another folder/drive. Missing config,
    // inaccessible process, or a transient Reset never guesses letterboxing.
    // Poll only once per 2.5 seconds, keeping registry/process/INI work off
    // the OpenXR per-frame hot path; refresh after HWND replacement.
    bool R23GameMenuIsLetterboxed(HWND gameWindow) noexcept
    {
        static HWND cachedWindow = nullptr;
        static DWORD cachedPid = 0;
        static ULONGLONG nextCheckMs = 0;
        static bool cachedLetterbox = false;
        const ULONGLONG now = GetTickCount64();
        // The cache belongs to the current owning game process, not just
        // the HWND: Windows can recycle an HWND across game restarts.
        // This cheap owner query avoids rereading INI files per XR frame.
        DWORD gamePid = 0;
        if (gameWindow)
            GetWindowThreadProcessId(gameWindow, &gamePid);
        if (!OutRunVrMenuAspect::ShouldRefreshMenuLetterboxConfig(
                reinterpret_cast<std::uintptr_t>(cachedWindow), cachedPid,
                nextCheckMs, reinterpret_cast<std::uintptr_t>(gameWindow),
                gamePid, now))
            return cachedLetterbox;
        const bool sameOwner = gamePid != 0 &&
            cachedWindow == gameWindow && cachedPid == gamePid;
        cachedWindow = gameWindow;
        cachedPid = gamePid;
        nextCheckMs = now + 2500;
        // A failed poll of the same game must not resize a valid menu.
        // Another HWND/PID never inherits the previous owner's settings.
        if (!sameOwner)
        {
            cachedLetterbox = false;
            R23ConfiguredMenuScale = 1.0f;
        }
        if (!gamePid)
            return cachedLetterbox;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,
            FALSE, gamePid);
        if (!process)
            return cachedLetterbox;
        wchar_t path[MAX_PATH]{};
        DWORD pathChars = MAX_PATH;
        const bool haveImagePath = QueryFullProcessImageNameW(
            process, 0, path, &pathChars) != 0;
        CloseHandle(process);
        if (!haveImagePath)
            return cachedLetterbox;
        wchar_t* filename = std::wcsrchr(path, L'\\');
        constexpr wchar_t configName[] = L"OutRun2006Tweaks.ini";
        if (!filename ||
            static_cast<std::size_t>(filename + 1 - path) +
                std::size(configName) > MAX_PATH)
            return cachedLetterbox;
        std::memcpy(filename + 1, configName, sizeof(configName));
        // Match Settings::UIScalingMode and Settings::UILetterboxing
        // compiled game defaults (both 1), including a first launch whose
        // INI exists but has no Graphics keys. The previous host-only zero
        // defaults disabled the native 4:3 crop although the game was
        // drawing 4:3 letterbox bars. A missing base file is not fatal when
        // a valid .user.ini provides the effective settings.
        int effectiveScalingMode = 1;
        int letterboxingMode = 1;
        bool foundConfig = false;
        float candidateMenuScale = 1.0f;
        const DWORD attributes = GetFileAttributesW(path);
        if (attributes != INVALID_FILE_ATTRIBUTES &&
            (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
        {
            foundConfig = true;
            candidateMenuScale =
                ReadMenuScaleOverride(path, candidateMenuScale);
            effectiveScalingMode = static_cast<int>(GetPrivateProfileIntW(
                L"Graphics", L"UIScalingMode", effectiveScalingMode, path));
            letterboxingMode = static_cast<int>(GetPrivateProfileIntW(
                L"Graphics", L"UILetterboxing", letterboxingMode, path));
        }
        // The F11 overlay persists overrides in OutRun2006Tweaks.user.ini.
        // Respect the same precedence as the game: otherwise the host may
        // crop an unletterboxed UI (or fail to crop a letterboxed one).
        constexpr wchar_t userConfigName[] =
            L"OutRun2006Tweaks.user.ini";
        if (static_cast<std::size_t>(filename + 1 - path) +
                std::size(userConfigName) <= MAX_PATH)
        {
            std::memcpy(filename + 1, userConfigName,
                sizeof(userConfigName));
            const DWORD userAttrs = GetFileAttributesW(path);
            if (userAttrs != INVALID_FILE_ATTRIBUTES &&
                (userAttrs & FILE_ATTRIBUTE_DIRECTORY) == 0)
            {
                foundConfig = true;
                candidateMenuScale =
                    ReadMenuScaleOverride(path, candidateMenuScale);
                effectiveScalingMode = static_cast<int>(
                    GetPrivateProfileIntW(L"Graphics", L"UIScalingMode",
                        effectiveScalingMode, path));
                letterboxingMode = static_cast<int>(
                    GetPrivateProfileIntW(L"Graphics", L"UILetterboxing",
                        letterboxingMode, path));
            }
        }
        // Publish only a recognized game-adjacent config. A failed same-owner
        // poll retains the last accepted snapshot; a new owner stays default.
        if (!foundConfig)
            return cachedLetterbox;
        R23ConfiguredMenuScale = candidateMenuScale;
        cachedLetterbox = OutRunVrMenuAspect::ShouldCropConfiguredMenu(
            effectiveScalingMode, letterboxingMode);
        return cachedLetterbox;
    }

    // FULL visual diagnosis intentionally samples often. This path remains
    // process-start opt-in via OUTRUN_VR_R23_PIXEL_PROBE.
    constexpr ULONGLONG R23PixelIntervalMs = 100;
    // FULL trace deliberately uses a denser grid than the old 5x3 probe.
    // It is still a diagnostic control, not a complete flare pixel census.
    constexpr UINT R23ProjectionSamplesX = 17;
    constexpr UINT R23ProjectionSamplesY = 11;
    constexpr UINT R23ProjectionSamplesPerEye =
        R23ProjectionSamplesX * R23ProjectionSamplesY;
    // Opt-in only: staging copies and Map polling are diagnostic GPU work.
    // A fixed process-start decision avoids environment queries per XR tick.
    bool R23PixelDiagnosticsEnabled() noexcept
    {
        static const bool enabled = []() noexcept {
            const char* value = std::getenv("OUTRUN_VR_R23_PIXEL_PROBE");
            return value != nullptr &&
                (std::strcmp(value, "1") == 0 ||
                 std::strcmp(value, "true") == 0 ||
                 std::strcmp(value, "TRUE") == 0);
        }();
        return enabled;
    }

    constexpr UINT R23SourceSamples = 8;
    constexpr DWORD R23TheaterRefreshWaitMs = 2;
    constexpr ULONGLONG R23TheaterRefreshLogIntervalMs = 5000;
    // OpenXR/VDXR commonly runs at 90 Hz while OutRun produces stereo at
    // roughly 60 Hz. Re-rendering the same Desktop Duplication source into the
    // projection swapchain on every HMD tick wastes GPU work, while falling
    // back to the theater quad exposes the raw SBS image. Keep the last
    // successfully released projection alive for intermediate HMD frames and
    // for short game-state/capture gaps.
    constexpr ULONGLONG R23CachedProjectionHoldMs = 1000;
    constexpr ULONGLONG R23PresentationDebounceMs = 750;
    constexpr ULONGLONG R23CachedProjectionLogIntervalMs = 5000;

    bool R23UsableGameplayBootstrapFrame(
        const OutRunVR::SharedRenderFrameState& frame) noexcept
    {
        constexpr std::uint32_t required =
            OutRunVR::RenderFrameStereoComplete |
            OutRunVR::RenderFrameWorldStereo |
            OutRunVR::RenderFrameDrawDuplicated |
            OutRunVR::RenderFrameEffectivePoseValid;

        if (!frame.frameId || !frame.sourcePoseSequence ||
            frame.presentationMode != OutRunVR::PresentationGameplay ||
            frame.state != OutRunVR::StereoSbsActive ||
            frame.failureReason != OutRunVR::StereoFailureNone ||
            frame.presentQpc <= 0 ||
            !frame.backbufferWidth || !frame.backbufferHeight ||
            (frame.flags & OutRunVR::RenderFramePresentInFlight) != 0 ||
            (frame.flags & required) != required)
            return false;

        if ((frame.flags & OutRunVR::RenderFrameDirectGpuTransport) == 0)
            return true;

        const std::uint32_t slot =
            frame.reserved[OutRunVR::RenderFrameDirectSlotIndex];
        const std::uint32_t generation =
            frame.reserved[OutRunVR::RenderFrameDirectGenerationIndex];
        const std::uint32_t width =
            frame.reserved[OutRunVR::RenderFrameDirectWidthIndex];
        const std::uint32_t height =
            frame.reserved[OutRunVR::RenderFrameDirectHeightIndex];
        const std::uint32_t leftHandle =
            frame.reserved[OutRunVR::RenderFrameDirectLeftHandleIndex];
        const std::uint32_t rightHandle =
            frame.reserved[OutRunVR::RenderFrameDirectRightHandleIndex];

        return slot < OutRunVR::RenderFrameRingSize &&
            generation != 0 &&
            leftHandle != 0 && rightHandle != 0 &&
            width != 0 && height != 0 &&
            width == frame.backbufferWidth &&
            height == frame.backbufferHeight;
    }

    std::uint64_t R23CachedProjectionSubmits = 0;
    std::uint64_t R42SameFrameProjectionReuses = 0;
    std::uint64_t R42ProjectionRefreshes = 0;
    ULONGLONG R23LastCachedProjectionLogMs = 0;
    bool R42FirstProjectionReuseLogged = false;
    std::uint64_t R23PresentationGraceFrames = 0;
    std::uint64_t R23TheaterRefreshAttempts = 0;
    std::uint64_t R23TheaterRefreshFresh = 0;
    ULONGLONG R23LastTheaterRefreshLogMs = 0;
    std::uint64_t R23GameplayTheaterFallbacks = 0;
    ULONGLONG R23LastGameplayFallbackLogMs = 0;


    struct R23FinalCounters
    {
        std::uint64_t r32FastDirect = 0;
        std::uint64_t exact = 0;
        std::uint64_t softGrace = 0;
        std::uint64_t direct = 0;
        std::uint64_t liveTheater = 0;
        std::uint64_t directFlat = 0;
        std::uint64_t cached = 0;
        std::uint64_t emergency = 0;
        std::uint64_t empty = 0;
        std::uint64_t mixed = 0;
        std::uint64_t anchoredLocal = 0;
        std::uint64_t alternateSerial = 0;
        bool alternateProjection = false;
        std::uint32_t alternateLayers = 0;
    };

    R23FinalCounters R23ReadFinalCounters() noexcept
    {
        using namespace OutRunVrR24BlackScreenGuard;
        return {
            OutRunVrR32DirectSubmit::FastDirectSubmits,
            ExactProjectionSubmits,
            SoftGraceProjectionSubmits,
            DirectSafeProjectionSubmits,
            LiveTheaterFallbacks,
            DirectFlatFallbacks,
            CachedLayerFallbacks,
            EmergencyLayerFallbacks,
            EmptyFrameFallbacks,
            MixedValidatedSubmits,
            OutRunVrR26RecenterHardening::AnchoredStartupFallbacks,
            OutRunVrSbsCaptureOverride::LastEndFrameReceiptSerial,
            OutRunVrSbsCaptureOverride::LastEndFrameReceiptProjection,
            OutRunVrSbsCaptureOverride::LastEndFrameReceiptLayerCount
        };
    }

    const char* R23ActualFinalKind(
        const R23FinalCounters& before,
        const R23FinalCounters& after,
        const char* requested) noexcept
    {
        if (after.r32FastDirect != before.r32FastDirect)
            return "projection-direct-r32-fast";
        // R26 can submit a LOCAL layer *before* R24 sees the empty request.
        // Do not report the requested direct-only miss as the final path.
        if (after.anchoredLocal != before.anchoredLocal) return "fallback-r26-local-quad";
        if (after.alternateSerial != before.alternateSerial)
        {
            if (!after.alternateLayers) return "no-layer";
            return after.alternateProjection ? "fallback-r19-projection" : "fallback-r19-quad";
        }
        if (after.exact != before.exact) return "projection-exact";
        if (after.softGrace != before.softGrace) return "projection-soft-grace";
        if (after.direct != before.direct) return "projection-direct-safe";
        if (after.cached != before.cached) return "fallback-cached-image";
        if (after.directFlat != before.directFlat) return "fallback-direct-flat";
        if (after.liveTheater != before.liveTheater) return "fallback-live-theater";
        if (after.emergency != before.emergency) return "fallback-emergency";
        if (after.empty != before.empty) return "no-layer";
        if (after.mixed != before.mixed) return "mixed-validated";
        return requested ? requested : "unclassified";
    }

    struct R23MetricWindow
    {
        std::vector<double> values;
        double sum = 0.0;
        double maximum = 0.0;
        R23MetricWindow() { values.reserve(1024); } // 120Hz * 5s

        void Add(double value)
        {
            if (!std::isfinite(value) || value < 0.0)
                return;
            values.push_back(value);
            sum += value;
            maximum = std::max(maximum, value);
        }

        double Average() const noexcept
        {
            return values.empty() ? 0.0 :
                sum / static_cast<double>(values.size());
        }

        double P95()
        {
            if (values.empty())
                return 0.0;
            const std::size_t index =
                std::min<std::size_t>(
                    values.size() - 1,
                    static_cast<std::size_t>(
                        std::ceil(values.size() * 0.95)) - 1);
            // Reporting immediately resets this unordered sample set.
            // Preserve nearest-rank P95 without copy/full sort on XR tick.
            std::nth_element(values.begin(), values.begin() + index, values.end());
            return values[index];
        }

        void Reset()
        {
            values.clear();
            sum = 0.0;
            maximum = 0.0;
        }
    };

    struct R23TransparentHash
    {
        using is_transparent = void;
        std::size_t operator()(std::string_view text) const noexcept
        {
            return std::hash<std::string_view>{}(text);
        }
    };
    struct R23TransparentEqual
    {
        using is_transparent = void;
        bool operator()(std::string_view a, std::string_view b) const noexcept
        {
            return a == b;
        }
    };
    struct R23PipelineWindow
    {
        // Own label storage but avoid constructing a string on every XR tick.
        using Counts = std::unordered_map<std::string, std::uint64_t,
            R23TransparentHash, R23TransparentEqual>;
        Counts rejects;
        Counts finals;
        R23MetricWindow capture;
        R23MetricWindow commit;
        R23MetricWindow render;
        R23MetricWindow endFrame;
        std::uint64_t frames = 0;

        static void Increment(Counts& counts, const char* key)
        {
            const auto it = counts.find(std::string_view(key));
            if (it != counts.end()) ++it->second;
            else counts.emplace(std::string(key), 1u);
        }
        void Note(const char* rejectReason, const char* finalKind,
            double captureMs, double commitMs,
            double renderMs, double endMs)
        {
            ++frames;
            if (rejectReason && *rejectReason &&
                std::strcmp(rejectReason, "not-evaluated") != 0 &&
                std::strcmp(rejectReason, "already-processed") != 0 &&
                std::strcmp(rejectReason, "committed-pending-render") != 0 &&
                std::strcmp(rejectReason, "displayed-fresh") != 0)
                Increment(rejects, rejectReason);
            if (finalKind && *finalKind)
                Increment(finals, finalKind);
            capture.Add(captureMs);
            commit.Add(commitMs);
            render.Add(renderMs);
            endFrame.Add(endMs);
        }

        static void AppendCounts(
            std::ostringstream& out,
            const Counts& counts)
        {
            bool first = true;
            for (const auto& item : counts)
            {
                if (!first) out << ",";
                first = false;
                out << item.first << ":" << item.second;
            }
            if (first) out << "none";
        }

        void AppendAndReset(std::ostringstream& out)
        {
            out << " intervalFrames=" << frames
                << " actualSubmits={";
            AppendCounts(out, finals);
            out << "} rejectCounts={";
            AppendCounts(out, rejects);
            out << "}"
                << " captureAvgMaxP95="
                << capture.Average() << "/"
                << capture.maximum << "/" << capture.P95()
                << " commitAvgMaxP95="
                << commit.Average() << "/"
                << commit.maximum << "/" << commit.P95()
                << " renderAvgMaxP95="
                << render.Average() << "/"
                << render.maximum << "/" << render.P95()
                << " endAvgMaxP95="
                << endFrame.Average() << "/"
                << endFrame.maximum << "/" << endFrame.P95();
            frames = 0;
            rejects.clear();
            finals.clear();
            capture.Reset();
            commit.Reset();
            render.Reset();
            endFrame.Reset();
        }
    };

    struct R23DirectHoldState
    {
        ID3D11Texture2D* eye[2]{};
        ID3D11ShaderResourceView* srv[2]{};
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        UINT width = 0;
        UINT height = 0;
        UINT mipLevels = 0;
        UINT arraySize = 0;
        std::uint32_t frameId = 0;
        std::uint32_t generation = 0;
        OutRunVrDirectHoldReuse::FrameKey copiedFrame{};
        bool valid = false;

        ~R23DirectHoldState()
        {
            for (int eyeIndex = 0; eyeIndex < 2; ++eyeIndex)
            {
                if (srv[eyeIndex]) srv[eyeIndex]->Release();
                if (eye[eyeIndex]) eye[eyeIndex]->Release();
            }
        }
    };
    R23DirectHoldState R23DirectHold{};

    // The producer's OpenSharedResource pair is immutable until its slot
    // identity changes. Cache the descriptor *validation*, never a borrowed
    // COM reference. Compare both live texture pointers as well as the
    // handles, transport/run generations and game PID: reset/reopen may reuse
    // a slot number or even the same numerical shared handle.
    struct R23DirectSlotDescriptor
    {
        ID3D11Texture2D* left = nullptr;
        ID3D11Texture2D* right = nullptr;
        std::uint32_t leftHandle = 0;
        std::uint32_t rightHandle = 0;
        std::uint32_t generation = 0;
        std::uint32_t runGeneration = 0;
        std::uint32_t gamePid = 0;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        D3D11_TEXTURE2D_DESC validated{};
        bool valid = false;
    };
    std::array<R23DirectSlotDescriptor, OutRunVR::RenderFrameRingSize>
        R23DirectSlotDescriptors{};

    void R23InvalidateDirectSlotDescriptors() noexcept
    {
        for (auto& descriptor : R23DirectSlotDescriptors)
            descriptor = {};
    }

    std::uint64_t R23HoldCopyPairs = 0;
    std::uint64_t R23HoldCopyReuseHits = 0;
    bool R23FirstDirectHoldLogged = false;
    bool R36FirstDirectBootstrapLogged = false;
    std::array<std::uint32_t, OutRunVR::RenderFrameRingSize>
        R37BootstrapSubmittedFrame{};
    std::array<std::uint32_t, OutRunVR::RenderFrameRingSize>
        R37BootstrapSubmittedGeneration{};

    bool R37FrameIdBefore(
        std::uint32_t candidate, std::uint32_t reference) noexcept
    {
        return candidate != reference &&
            static_cast<std::int32_t>(candidate - reference) < 0;
    }

    // Frame.v2 publication is pinned to the physical R26 producer slot
    // until an exact per-slot ACK (R26SelectFrameDescriptor). Retain release
    // intent, NOT a second copy of the shared texture or an unchecked IPC
    // snapshot. Every retry must prove the same live descriptor and pass the
    // common R32 EVENT/quarantine gate again on the host graphics thread.
    struct R41DirectRetirement
    {
        using Frame = OutRunVR::SharedRenderFrameState;
        using Identity = OutRunVrDirectRingSkipAck::FrameIdentity;
        using Owner = OutRunVrDirectRingSkipAck::SlotReadOwnership;
        std::array<Identity, OutRunVR::RenderFrameRingSize> retry{};
        std::uint32_t retryMask = 0;
        bool discardPending = false;
        Identity cutoff{};
        std::int64_t cutoffQpc = 0;
        std::uint64_t released = 0, deferred = 0, retried = 0, discarded = 0;

        void Release(const Frame& frame) noexcept
        {
            using namespace OutRunVrR32DirectSubmit;
            const auto slot = frame.reserved[OutRunVR::RenderFrameDirectSlotIndex];
            const auto id = FrameIdentity(frame);
            if (slot >= retry.size()) return;
            const auto bit = 1u << slot;
            retryMask &= ~bit;
            if (PublishSkippedFrame(frame))
            {
                ++released;
                R37BootstrapSubmittedFrame[slot] = id.frameId;
                R37BootstrapSubmittedGeneration[slot] = id.generation;
                return;
            }

            // An EVENT, quarantine, or already-published watermark for this
            // epoch is not a second release owner. An old epoch's busy EVENT
            // can temporarily obstruct this slot even after a producer reset.
            const auto& owner = Pending[slot].ownership;
            if (!OutRunVrDirectRingSkipAck::CanObserveEpoch(
                    {0, ActiveAckGeneration, ActiveAckRunGeneration, ActiveAckGamePid}, id, Before) ||
                (Owner::SameRun(owner.frame, id) && owner.frame.generation == id.generation &&
                 !owner.CanStart(id, Before)))
                return;
            retry[slot] = id;
            retryMask |= bit;
            ++deferred;
        }

        void Service(RenderFrameReader& reader, OutRunVrDirectRunEpoch::Cursor& run,
            std::uint32_t& cursor) noexcept
        {
            if (!discardPending && !retryMask) return;
            std::array<Frame, OutRunVR::RenderFrameRingSize> history{};
            std::size_t count = 0;
            // A torn transition snapshot cannot grant either release or
            // presentation authority. Retry on the next pump, even in Theater.
            if (!reader.ReadHistory(history, count)) return;
            const bool hadDiscard = std::exchange(discardPending, false);
            const auto mask = std::exchange(retryMask, 0u);
            const auto direct = [&](const Frame& f) noexcept {
                // An unsampled, completed pair may already carry Theater
                // telemetry at race exit. It still owns a producer slot.
                return f.frameId && f.state == OutRunVR::StereoSbsActive &&
                    (f.flags & OutRunVR::RenderFrameDirectGpuTransport) != 0 &&
                    (f.flags & OutRunVR::RenderFramePresentInFlight) == 0 &&
                    f.reserved[OutRunVR::RenderFrameDirectGenerationIndex] &&
                    f.reserved[OutRunVR::RenderFrameDirectSlotIndex] ==
                        static_cast<std::size_t>(&f - history.data());
            };
            const auto newest = OutRunVrDirectRingLatest::Pick(history.data(), count,
                direct, direct, [](const Frame& f) noexcept {
                    return f.reserved[OutRunVR::RenderFrameDirectGenerationIndex];
                }, R37FrameIdBefore);
            if (newest.index == OutRunVrDirectRingLatest::NoIndex) return;
            const auto top = OutRunVrR32DirectSubmit::FrameIdentity(history[newest.index]);
            const bool discard = hadDiscard &&
                (!cutoff.gamePid || Owner::SameRun(cutoff, top)) &&
                (!cutoff.generation || cutoff.generation == top.generation);
            if (discard && run.Observe({top.runGeneration, top.gamePid})) cursor = 0;
            std::uint32_t through = 0;

            for (std::size_t i = 0; i < count; ++i)
            {
                const auto& frame = history[i];
                if (!direct(frame)) continue;
                const auto id = OutRunVrR32DirectSubmit::FrameIdentity(frame);
                if (!Owner::SameRun(id, top) || id.generation != top.generation) continue;
                const auto& old = retry[i];
                const bool retryLive = (mask & (1u << i)) && Owner::SameRun(id, old) &&
                    id.generation == old.generation && id.frameId == old.frameId;
                // R9 stamps the start of Present in the same QPC domain.
                // latestSlot can be mono/zero or unreadable at the boundary.
                // In that case a later stable snapshot may contain *new*
                // frames. Never consume them as part of the old discard.
                const bool skip = discard && (!cursor || R37FrameIdBefore(cursor, id.frameId)) &&
                    (!cutoffQpc || frame.presentQpc <= cutoffQpc) &&
                    (!cutoff.frameId || id.frameId == cutoff.frameId ||
                     R37FrameIdBefore(id.frameId, cutoff.frameId));
                if (skip && (!through || R37FrameIdBefore(through, id.frameId)))
                    through = id.frameId;
                if (!retryLive && !skip) continue;
                if (retryLive) ++retried;
                Release(frame);
            }

            // The discarded window is closed only after transferring every
            // never-read release. Do not reset the cursor for a frame-zero
            // mono marker, or move it backwards in the same run.
            if (through)
            {
                cursor = through;
                ++discarded;
            }
        }

        void Discard(RenderFrameReader& reader, OutRunVrDirectRunEpoch::Cursor& run,
            std::uint32_t& cursor) noexcept
        {
            // A different row may be torn while latestSlot is stable. Do
            // not widen this discard across a restart or a later fresh pair.
            LARGE_INTEGER now{};
            cutoffQpc = QueryPerformanceCounter(&now) ? now.QuadPart : 0;
            cutoff = {0, 0, run.active.runGeneration, run.active.gamePid};
            Frame boundary{};
            if (reader.Read(boundary))
            {
                cutoff = OutRunVrR32DirectSubmit::FrameIdentity(boundary);
                if ((boundary.flags & OutRunVR::RenderFrameDirectGpuTransport) == 0 ||
                    (boundary.flags & OutRunVR::RenderFramePresentInFlight) != 0)
                    cutoff.frameId = cutoff.generation = 0;
            }
            discardPending = true;
            Service(reader, run, cursor);
        }
    };

    void R23ReleaseDirectHoldResources() noexcept
    {
        for (int eye = 0; eye < 2; ++eye)
        {
            ReleaseCom(R23DirectHold.srv[eye]);
            ReleaseCom(R23DirectHold.eye[eye]);
        }
        R23DirectHold.format = DXGI_FORMAT_UNKNOWN;
        R23DirectHold.width = 0;
        R23DirectHold.height = 0;
        R23DirectHold.mipLevels = 0;
        R23DirectHold.arraySize = 0;
        R23DirectHold.frameId = 0;
        R23DirectHold.generation = 0;
        R23DirectHold.copiedFrame = {};
        R23DirectHold.valid = false;
    }

    void R23InvalidateDirectHold() noexcept
    {
        R23DirectHold.frameId = 0;
        R23DirectHold.generation = 0;
        R23DirectHold.copiedFrame = {};
        R23DirectHold.valid = false;
    }

    bool R23StageDirectHold(StereoCompositor& c,
        const OutRunVR::SharedRenderFrameState& frame,
        const D3D11_TEXTURE2D_DESC& validatedDesc)
    {
        const std::uint32_t slot =
            frame.reserved[OutRunVR::RenderFrameDirectSlotIndex];
        const std::uint32_t generation =
            frame.reserved[OutRunVR::RenderFrameDirectGenerationIndex];
        if (!c.context_ || !c.device_ || slot >= OutRunVR::RenderFrameRingSize ||
            !frame.frameId || !generation || !c.directLeft_[slot] ||
            !c.directRight_[slot])
            return false;

        // R23ValidateDirectResourceSize already fetched both D3D11 descriptors
        // after PrepareDirectStereoSource. Reuse that validated snapshot here
        // instead of making two more per-frame COM GetDesc calls in the hot path.
        // The candidate frame is checked for stability before entering commit.
        const auto& left = validatedDesc;
        const bool recreate =
            !R23DirectHold.eye[0] || !R23DirectHold.eye[1] ||
            !R23DirectHold.srv[0] || !R23DirectHold.srv[1] ||
            R23DirectHold.width != left.Width ||
            R23DirectHold.height != left.Height ||
            R23DirectHold.mipLevels != left.MipLevels ||
            R23DirectHold.arraySize != left.ArraySize ||
            R23DirectHold.format != left.Format;
        if (recreate)
        {
            R23ReleaseDirectHoldResources();
            D3D11_TEXTURE2D_DESC hold = left;
            hold.Usage = D3D11_USAGE_DEFAULT;
            hold.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            hold.CPUAccessFlags = 0;
            hold.MiscFlags = 0;
            for (int eye = 0; eye < 2; ++eye)
            {
                if (FAILED(c.device_->CreateTexture2D(
                        &hold, nullptr, &R23DirectHold.eye[eye])) ||
                    !R23DirectHold.eye[eye] ||
                    FAILED(c.device_->CreateShaderResourceView(
                        R23DirectHold.eye[eye], nullptr,
                        &R23DirectHold.srv[eye])) ||
                    !R23DirectHold.srv[eye])
                {
                    R23ReleaseDirectHoldResources();
                    return false;
                }
            }
            R23DirectHold.width = left.Width;
            R23DirectHold.height = left.Height;
            R23DirectHold.mipLevels = left.MipLevels;
            R23DirectHold.arraySize = left.ArraySize;
            R23DirectHold.format = left.Format;
        }

        // A projection retry of the exact same immutable producer frame must
        // not queue a second pair of full-eye GPU copies. This is only valid
        // while the hold textures and BOTH shared source objects are unchanged;
        // Reset, re-open, another slot/run, or a changed frame must copy anew.
        const OutRunVrDirectHoldReuse::FrameKey incoming{
            frame.frameId, slot, generation,
            frame.reserved[OutRunVR::RenderFrameRunGenerationIndex],
            frame.clientPid,
            frame.reserved[OutRunVR::RenderFrameDirectLeftHandleIndex],
            frame.reserved[OutRunVR::RenderFrameDirectRightHandleIndex],
            reinterpret_cast<std::uintptr_t>(c.directLeft_[slot]),
            reinterpret_cast<std::uintptr_t>(c.directRight_[slot])
        };
        if (!recreate && OutRunVrDirectHoldReuse::CanReuse(
                R23DirectHold.valid, R23DirectHold.copiedFrame, incoming))
        {
            ++R23HoldCopyReuseHits;
            return true;
        }

        // Reserve source ownership before touching either shared eye. An EVENT
        // after the copy protects the producer even if rendering fails later.
        // Subsequent blits only sample the host-owned pair on the same context.
        if (c.context_ != OutRunVrFinalTest::Context ||
            !OutRunVrR32DirectSubmit::BeginProducerRead(frame))
            return false;
        c.context_->CopyResource(R23DirectHold.eye[0], c.directLeft_[slot]);
        c.context_->CopyResource(R23DirectHold.eye[1], c.directRight_[slot]);
        OutRunVrR32DirectSubmit::EndProducerRead(frame);
        ++R23HoldCopyPairs;
        R23DirectHold.copiedFrame = incoming;
        R23DirectHold.frameId = frame.frameId;
        R23DirectHold.generation = generation;
        R23DirectHold.valid = true;
        if (!R23FirstDirectHoldLogged)
        {
            R23FirstDirectHoldLogged = true;
            std::cout
                << "DirectGPU single-copy production path active; legacy private snapshot/fence bypassed and grace projection samples only host-owned hold textures.\n";
        }
        return true;
    }

    const char* R23SourceKindName(OutRunVrR23VerifiedBundle::SourceKind kind)
    {
        using OutRunVrR23VerifiedBundle::SourceKind;
        switch (kind)
        {
        case SourceKind::ClassicSbs: return "classic-sbs";
        case SourceKind::DirectGpu: return "direct-gpu";
        default: return "none";
        }
    }

    std::string R23GameBuildTag(
        const OutRunVR::SharedRenderFrameState& frame)
    {
        char tag[13]{};
        std::memcpy(tag,
            &frame.reserved[
                OutRunVR::RenderFrameGameBuildTag0Index],
            12);
        tag[12] = '\0';
        std::size_t length = 0;
        while (length < 12 && tag[length] != '\0')
            ++length;
        return std::string(tag, length);
    }

    float R23HalfToFloat(std::uint16_t value)
    {
        const std::uint32_t sign = static_cast<std::uint32_t>(value & 0x8000u) << 16;
        std::uint32_t exponent = (value >> 10) & 0x1Fu;
        std::uint32_t mantissa = value & 0x03FFu;
        std::uint32_t bits = 0;
        if (exponent == 0)
        {
            if (mantissa == 0) bits = sign;
            else
            {
                int unbiased = -14;
                while ((mantissa & 0x0400u) == 0) { mantissa <<= 1; --unbiased; }
                mantissa &= 0x03FFu;
                bits = sign | (static_cast<std::uint32_t>(unbiased + 127) << 23) |
                    (mantissa << 13);
            }
        }
        else if (exponent == 0x1Fu)
            bits = sign | 0x7F800000u | (mantissa << 13);
        else
            bits = sign | ((exponent + 112u) << 23) | (mantissa << 13);
        float out = 0.0f;
        std::memcpy(&out, &bits, sizeof(out));
        return out;
    }

    bool R23DecodeRgb(const std::uint8_t* p, DXGI_FORMAT format, float rgb[3])
    {
        if (!p || !rgb) return false;
        if (format == DXGI_FORMAT_B8G8R8A8_UNORM ||
            format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB)
        {
            rgb[0] = p[2] / 255.0f; rgb[1] = p[1] / 255.0f; rgb[2] = p[0] / 255.0f;
            return true;
        }
        if (format == DXGI_FORMAT_R8G8B8A8_UNORM ||
            format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB)
        {
            rgb[0] = p[0] / 255.0f; rgb[1] = p[1] / 255.0f; rgb[2] = p[2] / 255.0f;
            return true;
        }
        if (format == DXGI_FORMAT_R16G16B16A16_FLOAT)
        {
            const auto* h = reinterpret_cast<const std::uint16_t*>(p);
            rgb[0] = R23HalfToFloat(h[0]); rgb[1] = R23HalfToFloat(h[1]); rgb[2] = R23HalfToFloat(h[2]);
            return true;
        }
        return false;
    }

    bool R23DecodeAlpha(const std::uint8_t* p, DXGI_FORMAT format, float& alpha)
    {
        if (!p) return false;
        if (format == DXGI_FORMAT_B8G8R8A8_UNORM ||
            format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB ||
            format == DXGI_FORMAT_R8G8B8A8_UNORM ||
            format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB)
        {
            alpha = p[3] / 255.0f;
            return true;
        }
        if (format == DXGI_FORMAT_R16G16B16A16_FLOAT)
        {
            const auto* h = reinterpret_cast<const std::uint16_t*>(p);
            alpha = R23HalfToFloat(h[3]);
            return std::isfinite(alpha);
        }
        return false;
    }

    bool R23ProjectionFormatIsSrgb(DXGI_FORMAT format) noexcept
    {
        return format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB ||
            format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    }

    float R23SrgbToLinear(float value) noexcept
    {
        if (!std::isfinite(value) || value <= 0.0f)
            return 0.0f;
        if (value >= 1.0f)
            return 1.0f;
        return value <= 0.04045f
            ? value / 12.92f
            : std::pow((value + 0.055f) / 1.055f, 2.4f);
    }

    UINT R23BytesPerPixel(DXGI_FORMAT format)
    {
        return format == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8u : 4u;
    }

    struct R23AsyncPixelProbe
    {
        ID3D11Texture2D* sourceStage = nullptr;
        ID3D11Texture2D* projectionStage = nullptr;
        ID3D11Texture2D* theaterStage = nullptr;
        DXGI_FORMAT sourceFormat = DXGI_FORMAT_UNKNOWN;
        DXGI_FORMAT projectionFormat = DXGI_FORMAT_UNKNOWN;
        DXGI_FORMAT theaterFormat = DXGI_FORMAT_UNKNOWN;
        bool sourcePending = false;
        bool projectionPending = false;
        bool theaterPending = false;
        ULONGLONG lastSourceScheduleMs = 0;
        ULONGLONG lastProjectionScheduleMs = 0;
        ULONGLONG lastTheaterScheduleMs = 0;
        std::uint64_t sourceMapDefers = 0;
        std::uint64_t projectionMapDefers = 0;
        std::uint64_t theaterMapDefers = 0;
        std::uint32_t projectionFrameId = 0;
        std::uint32_t projectionPoseSequence = 0;
        OutRunVrR23VerifiedBundle::SourceKind projectionKind =
            OutRunVrR23VerifiedBundle::SourceKind::None;
        std::uint64_t projectionFinalReceiptSerial = 0;
        bool projectionFinalKnown = false;
        bool projectionFinalSubmitted = false;
        bool projectionViewMetadataValid = false;
        std::array<XrPosef, 2> projectionViewPose{};
        std::array<XrFovf, 2> projectionViewFov{};
        bool theaterFinalKnown = false;
        bool theaterFinalSubmitted = false;

        ~R23AsyncPixelProbe()
        {
            ReleaseCom(sourceStage);
            ReleaseCom(projectionStage);
            ReleaseCom(theaterStage);
        }

        bool EnsureStage(ID3D11Device* device, ID3D11Texture2D*& stage,
            DXGI_FORMAT& cachedFormat, DXGI_FORMAT format, UINT width)
        {
            if (stage && cachedFormat == format)
                return true;
            ReleaseCom(stage);
            cachedFormat = DXGI_FORMAT_UNKNOWN;
            D3D11_TEXTURE2D_DESC d{};
            d.Width = width; d.Height = 1; d.MipLevels = 1; d.ArraySize = 1;
            d.Format = format; d.SampleDesc.Count = 1;
            d.Usage = D3D11_USAGE_STAGING; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            const HRESULT hr = device->CreateTexture2D(&d, nullptr, &stage);
            if (FAILED(hr) || !stage)
            {
                std::cerr << "[R23 pixel] CreateTexture2D staging failed hr=0x"
                          << std::hex << static_cast<unsigned long>(hr) << std::dec << "\n";
                return false;
            }
            cachedFormat = format;
            return true;
        }

        void ConsumeSource(ID3D11DeviceContext* context)
        {
            if (!sourcePending || !sourceStage || !context) return;
            D3D11_MAPPED_SUBRESOURCE mapped{};
            const HRESULT hr = context->Map(sourceStage, 0, D3D11_MAP_READ,
                D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
            if (hr == DXGI_ERROR_WAS_STILL_DRAWING) { ++sourceMapDefers; return; }
            if (FAILED(hr) || !mapped.pData)
            {
                std::cerr << "[R23 pixel] source-game-uv async Map failed hr=0x"
                          << std::hex << static_cast<unsigned long>(hr) << std::dec << "\n";
                sourcePending = false;
                return;
            }

            float minRgb[3]{ 1.0e30f, 1.0e30f, 1.0e30f };
            float maxRgb[3]{ -1.0e30f, -1.0e30f, -1.0e30f };
            double sumRgb[3]{};
            std::uint32_t finitePixels = 0, nonFinitePixels = 0;
            const UINT bpp = R23BytesPerPixel(sourceFormat);
            const auto* row = static_cast<const std::uint8_t*>(mapped.pData);
            for (UINT i = 0; i < R23SourceSamples; ++i)
            {
                float rgb[3]{};
                if (!R23DecodeRgb(row + static_cast<std::size_t>(i) * bpp, sourceFormat, rgb))
                    continue;
                const bool finite = std::isfinite(rgb[0]) && std::isfinite(rgb[1]) && std::isfinite(rgb[2]);
                if (!finite) { ++nonFinitePixels; continue; }
                ++finitePixels;
                for (int c = 0; c < 3; ++c)
                {
                    minRgb[c] = std::min(minRgb[c], rgb[c]);
                    maxRgb[c] = std::max(maxRgb[c], rgb[c]);
                    sumRgb[c] += rgb[c];
                }
            }
            context->Unmap(sourceStage, 0);
            sourcePending = false;
            const double denom = finitePixels ? static_cast<double>(finitePixels) : 1.0;
            std::cout << "[R23 pixel] source-game-uv samples=" << R23SourceSamples
                      << " finite=" << finitePixels << " nonFinitePixels=" << nonFinitePixels
                      << " rgbMin=" << minRgb[0] << "," << minRgb[1] << "," << minRgb[2]
                      << " rgbMax=" << maxRgb[0] << "," << maxRgb[1] << "," << maxRgb[2]
                      << " rgbMean=" << sumRgb[0] / denom << "," << sumRgb[1] / denom << "," << sumRgb[2] / denom
                      << " mapDefers=" << sourceMapDefers << "\n";
        }

        void ConsumeProjection(ID3D11DeviceContext* context)
        {
            if (!projectionPending || !projectionStage || !context) return;
            D3D11_MAPPED_SUBRESOURCE mapped{};
            const HRESULT hr = context->Map(projectionStage, 0, D3D11_MAP_READ,
                D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
            if (hr == DXGI_ERROR_WAS_STILL_DRAWING) { ++projectionMapDefers; return; }
            if (FAILED(hr) || !mapped.pData)
            {
                std::ostringstream out;
                out << "[VR TRACE XR PIXEL GRID FULL] phase=MAP_FAILED hr=0x"
                    << std::hex << static_cast<unsigned long>(hr) << std::dec
                    << " frame=" << projectionFrameId
                    << " poseSequence=" << projectionPoseSequence
                    << " mapDefers=" << projectionMapDefers << "\n";
                OutRunVrEmitFullTrace(out.str());
                projectionPending = false;
                return;
            }

            const UINT bpp = R23BytesPerPixel(projectionFormat);
            const auto* row = static_cast<const std::uint8_t*>(mapped.pData);
            const bool srgb = R23ProjectionFormatIsSrgb(projectionFormat);
            float minRgb[2][3]{
                {1.0e30f,1.0e30f,1.0e30f},
                {1.0e30f,1.0e30f,1.0e30f}};
            float maxRgb[2][3]{
                {-1.0e30f,-1.0e30f,-1.0e30f},
                {-1.0e30f,-1.0e30f,-1.0e30f}};
            double sumRgb[2][3]{};
            std::uint32_t finite[2]{};
            std::uint64_t rawHash[2]{
                1469598103934665603ull,
                1469598103934665603ull};
            std::uint64_t rgbHash[2]{
                1469598103934665603ull,
                1469598103934665603ull};
            std::uint64_t alphaHash[2]{
                1469598103934665603ull,
                1469598103934665603ull};
            float decoded[2][R23ProjectionSamplesPerEye][3]{};
            float decodedAlpha[2][R23ProjectionSamplesPerEye]{};
            bool valid[2][R23ProjectionSamplesPerEye]{};
            bool alphaValid[2][R23ProjectionSamplesPerEye]{};

            const bool bgra =
                projectionFormat == DXGI_FORMAT_B8G8R8A8_UNORM ||
                projectionFormat == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
            for (UINT eye=0; eye<2; ++eye)
            {
                for (UINT i=0; i<R23ProjectionSamplesPerEye; ++i)
                {
                    const auto* pixel=row+
                        static_cast<std::size_t>(
                            eye*R23ProjectionSamplesPerEye+i)*bpp;
                    for(UINT byte=0;byte<bpp;++byte)
                    {
                        rawHash[eye]^=pixel[byte];
                        rawHash[eye]*=1099511628211ull;
                    }
                    if (bpp == 4)
                    {
                        const UINT rgbBytes[3]{
                            bgra ? 2u : 0u, 1u, bgra ? 0u : 2u};
                        for (UINT byte : rgbBytes)
                        {
                            rgbHash[eye]^=pixel[byte];
                            rgbHash[eye]*=1099511628211ull;
                        }
                        alphaHash[eye]^=pixel[3];
                        alphaHash[eye]*=1099511628211ull;
                    }
                    else
                    {
                        for (UINT byte=0; byte<6; ++byte)
                        {
                            rgbHash[eye]^=pixel[byte];
                            rgbHash[eye]*=1099511628211ull;
                        }
                        for (UINT byte=6; byte<8; ++byte)
                        {
                            alphaHash[eye]^=pixel[byte];
                            alphaHash[eye]*=1099511628211ull;
                        }
                    }

                    float rgb[3]{};
                    const bool ok=R23DecodeRgb(
                        pixel,projectionFormat,rgb) &&
                        std::isfinite(rgb[0]) &&
                        std::isfinite(rgb[1]) &&
                        std::isfinite(rgb[2]);
                    valid[eye][i]=ok;
                    float alpha=0.0f;
                    alphaValid[eye][i]=R23DecodeAlpha(
                        pixel,projectionFormat,alpha);
                    decodedAlpha[eye][i]=alpha;
                    if(!ok) continue;
                    ++finite[eye];
                    for(int channel=0;channel<3;++channel)
                    {
                        decoded[eye][i][channel]=rgb[channel];
                        minRgb[eye][channel]=std::min(
                            minRgb[eye][channel],rgb[channel]);
                        maxRgb[eye][channel]=std::max(
                            maxRgb[eye][channel],rgb[channel]);
                        sumRgb[eye][channel]+=rgb[channel];
                    }
                }
            }

            double pairAbsEncodedSum=0.0;
            double pairAbsEncodedMax=0.0;
            double pairAbsLinearSum=0.0;
            double pairAbsLinearMax=0.0;
            std::uint32_t pairChannels=0;
            for(UINT i=0;i<R23ProjectionSamplesPerEye;++i)
            {
                if(!valid[0][i]||!valid[1][i]) continue;
                for(int channel=0;channel<3;++channel)
                {
                    const double left=decoded[0][i][channel];
                    const double right=decoded[1][i][channel];
                    const double encodedDelta=std::fabs(left-right);
                    pairAbsEncodedSum+=encodedDelta;
                    pairAbsEncodedMax=std::max(
                        pairAbsEncodedMax,encodedDelta);
                    const double leftLinear=srgb
                        ? R23SrgbToLinear(static_cast<float>(left)) : left;
                    const double rightLinear=srgb
                        ? R23SrgbToLinear(static_cast<float>(right)) : right;
                    const double linearDelta=
                        std::fabs(leftLinear-rightLinear);
                    pairAbsLinearSum+=linearDelta;
                    pairAbsLinearMax=std::max(
                        pairAbsLinearMax,linearDelta);
                    ++pairChannels;
                }
            }

            double brightMax[2]{};
            double brightWeight[2]{};
            double brightX[2]{};
            double brightY[2]{};
            for (UINT eye=0; eye<2; ++eye)
            {
                for (UINT i=0; i<R23ProjectionSamplesPerEye; ++i)
                {
                    if (!valid[eye][i]) continue;
                    const double r=srgb ? R23SrgbToLinear(decoded[eye][i][0])
                                        : decoded[eye][i][0];
                    const double g=srgb ? R23SrgbToLinear(decoded[eye][i][1])
                                        : decoded[eye][i][1];
                    const double b=srgb ? R23SrgbToLinear(decoded[eye][i][2])
                                        : decoded[eye][i][2];
                    const double lum=0.2126*r+0.7152*g+0.0722*b;
                    brightMax[eye]=std::max(brightMax[eye],lum);
                }
                const double threshold=brightMax[eye]*0.65;
                if (brightMax[eye] > 0.0)
                {
                    for (UINT i=0; i<R23ProjectionSamplesPerEye; ++i)
                    {
                        if (!valid[eye][i]) continue;
                        const double r=srgb ? R23SrgbToLinear(decoded[eye][i][0])
                                            : decoded[eye][i][0];
                        const double g=srgb ? R23SrgbToLinear(decoded[eye][i][1])
                                            : decoded[eye][i][1];
                        const double b=srgb ? R23SrgbToLinear(decoded[eye][i][2])
                                            : decoded[eye][i][2];
                        const double lum=0.2126*r+0.7152*g+0.0722*b;
                        if (lum < threshold) continue;
                        const UINT ix=i%R23ProjectionSamplesX;
                        const UINT iy=i/R23ProjectionSamplesX;
                        const double x=(static_cast<double>(ix)+1.0)/
                            (static_cast<double>(R23ProjectionSamplesX)+1.0);
                        const double y=(static_cast<double>(iy)+1.0)/
                            (static_cast<double>(R23ProjectionSamplesY)+1.0);
                        brightWeight[eye]+=lum;
                        brightX[eye]+=x*lum;
                        brightY[eye]+=y*lum;
                    }
                }
                if (brightWeight[eye] > 0.0)
                {
                    brightX[eye]/=brightWeight[eye];
                    brightY[eye]/=brightWeight[eye];
                }
            }

            context->Unmap(projectionStage, 0);
            projectionPending = false;

            LARGE_INTEGER qpc{};
            QueryPerformanceCounter(&qpc);
            std::ostringstream out;
            out << "[VR TRACE XR PIXEL GRID FULL]"
                << " qpc=" << qpc.QuadPart
                << " frame=" << projectionFrameId
                << " poseSequence=" << projectionPoseSequence
                << " source=" << R23SourceKindName(projectionKind)
                << " finalSubmissionKnown=" << (projectionFinalKnown ? 1 : 0)
                << " finalSubmitted=" << (projectionFinalSubmitted ? 1 : 0)
                << " finalReceiptSerial=" << projectionFinalReceiptSerial
                << " format=" << static_cast<unsigned>(projectionFormat)
                << " transfer=" << (srgb ? "SRGB" : "LINEAR_OR_UNORM")
                << " traceRevision=LENS_POST01549_R9"
                << " metricRole=SAME_INDEX_CONTROL_NOT_STEREO_CORRESPONDENCE"
                << " coverage=UNIFORM_GRID_NOT_FLARE_CENSUS"
                << " brightMetricRole=GLOBAL_BRIGHT_NEGATIVE_CONTROL_NOT_FLARE_ROI"
                << " rawGridRetainedForOfflineFlareRoi=1"
                << " grid=" << R23ProjectionSamplesX << "x"
                << R23ProjectionSamplesY
                << " finiteL=" << finite[0]
                << " finiteR=" << finite[1]
                << " rgbaHashL=0x" << std::hex << rawHash[0]
                << " rgbaHashR=0x" << rawHash[1]
                << " rgbHashL=0x" << rgbHash[0]
                << " rgbHashR=0x" << rgbHash[1]
                << " alphaHashL=0x" << alphaHash[0]
                << " alphaHashR=0x" << alphaHash[1] << std::dec
                << " minL=" << minRgb[0][0] << "," << minRgb[0][1] << "," << minRgb[0][2]
                << " maxL=" << maxRgb[0][0] << "," << maxRgb[0][1] << "," << maxRgb[0][2]
                << " meanL="
                << sumRgb[0][0]/(finite[0]?finite[0]:1) << ","
                << sumRgb[0][1]/(finite[0]?finite[0]:1) << ","
                << sumRgb[0][2]/(finite[0]?finite[0]:1)
                << " minR=" << minRgb[1][0] << "," << minRgb[1][1] << "," << minRgb[1][2]
                << " maxR=" << maxRgb[1][0] << "," << maxRgb[1][1] << "," << maxRgb[1][2]
                << " meanR="
                << sumRgb[1][0]/(finite[1]?finite[1]:1) << ","
                << sumRgb[1][1]/(finite[1]?finite[1]:1) << ","
                << sumRgb[1][2]/(finite[1]?finite[1]:1)
                << " pairAbsEncodedMean="
                << (pairChannels ? pairAbsEncodedSum/pairChannels : 0.0)
                << " pairAbsEncodedMax=" << pairAbsEncodedMax
                << " pairAbsLinearMean="
                << (pairChannels ? pairAbsLinearSum/pairChannels : 0.0)
                << " pairAbsLinearMax=" << pairAbsLinearMax
                << " brightMaxL=" << brightMax[0]
                << " brightMaxR=" << brightMax[1]
                << " brightCentroidL=" << brightX[0] << "," << brightY[0]
                << " brightCentroidR=" << brightX[1] << "," << brightY[1]
                << " brightDisparity="
                << (brightX[1]-brightX[0]) << ","
                << (brightY[1]-brightY[0])
                << " sampleViewValid="
                << (projectionViewMetadataValid ? 1 : 0);
            if (projectionViewMetadataValid)
            {
                for (UINT eye=0; eye<2; ++eye)
                {
                    out << " samplePose" << eye << "="
                        << projectionViewPose[eye].position.x << ","
                        << projectionViewPose[eye].position.y << ","
                        << projectionViewPose[eye].position.z << ","
                        << projectionViewPose[eye].orientation.x << ","
                        << projectionViewPose[eye].orientation.y << ","
                        << projectionViewPose[eye].orientation.z << ","
                        << projectionViewPose[eye].orientation.w
                        << " sampleFov" << eye << "="
                        << projectionViewFov[eye].angleLeft << ","
                        << projectionViewFov[eye].angleRight << ","
                        << projectionViewFov[eye].angleUp << ","
                        << projectionViewFov[eye].angleDown;
                }
            }
            out << " mapDefers=" << projectionMapDefers
                << " samplesL=";
            for(UINT i=0;i<R23ProjectionSamplesPerEye;++i)
            {
                if(i) out << ";";
                out << i << ":" << decoded[0][i][0] << ","
                    << decoded[0][i][1] << "," << decoded[0][i][2] << ","
                    << (alphaValid[0][i] ? decodedAlpha[0][i] : -1.0f);
            }
            out << " samplesR=";
            for(UINT i=0;i<R23ProjectionSamplesPerEye;++i)
            {
                if(i) out << ";";
                out << i << ":" << decoded[1][i][0] << ","
                    << decoded[1][i][1] << "," << decoded[1][i][2] << ","
                    << (alphaValid[1][i] ? decodedAlpha[1][i] : -1.0f);
            }
            out << "\n";
            OutRunVrEmitFullTrace(out.str());
        }

        void ConsumeTheater(ID3D11DeviceContext* context)
        {
            if (!theaterPending || !theaterStage || !context) return;
            D3D11_MAPPED_SUBRESOURCE mapped{};
            const HRESULT hr = context->Map(theaterStage, 0, D3D11_MAP_READ,
                D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
            if (hr == DXGI_ERROR_WAS_STILL_DRAWING) { ++theaterMapDefers; return; }
            if (FAILED(hr) || !mapped.pData)
            {
                std::cerr << "[R23 pixel] theater async Map failed hr=0x"
                          << std::hex << static_cast<unsigned long>(hr) << std::dec << "\n";
                theaterPending = false;
                return;
            }
            float rgb[3]{};
            const bool decoded = R23DecodeRgb(
                static_cast<const std::uint8_t*>(mapped.pData), theaterFormat, rgb);
            const bool finite = decoded && std::isfinite(rgb[0]) &&
                std::isfinite(rgb[1]) && std::isfinite(rgb[2]);
            context->Unmap(theaterStage, 0);
            theaterPending = false;
            std::cout << "[R23 pixel] theater finalSubmissionKnown="
                      << (theaterFinalKnown ? 1 : 0)
                      << " finalSubmitted=" << (theaterFinalSubmitted ? 1 : 0)
                      << " finite=" << (finite ? 1 : 0)
                      << " rgb=" << rgb[0] << "," << rgb[1] << "," << rgb[2]
                      << " mapDefers=" << theaterMapDefers << "\n";
        }

        void TryConsume(ID3D11DeviceContext* context)
        {
            if (!R23PixelDiagnosticsEnabled()) return;
            ConsumeSource(context);
            ConsumeProjection(context);
            ConsumeTheater(context);
        }

        void NoteFinalSubmission(
            std::uint64_t submissionSerialBefore,
            std::uint64_t submissionSerialAfter)
        {
            if (!R23PixelDiagnosticsEnabled() ||
                submissionSerialAfter <= submissionSerialBefore)
                return;
            const bool submitted =
                OutRunVrR23RuntimeHardening::LastSubmittedLayer.load(std::memory_order_acquire);
            const std::uint32_t frameId =
                OutRunVrR23RuntimeHardening::LastSubmittedFrameId.load(std::memory_order_acquire);
            const auto kind = static_cast<OutRunVrR23VerifiedBundle::SourceKind>(
                OutRunVrR23RuntimeHardening::LastSubmittedKind.load(std::memory_order_acquire));

            if (projectionPending && !projectionFinalKnown &&
                frameId == projectionFrameId && kind == projectionKind)
            {
                projectionFinalKnown = true;
                projectionFinalSubmitted = submitted;
                projectionFinalReceiptSerial = submissionSerialAfter;
            }
            if (theaterPending && !theaterFinalKnown &&
                kind == OutRunVrR23VerifiedBundle::SourceKind::None)
            {
                theaterFinalKnown = true;
                theaterFinalSubmitted = submitted;
            }
        }

        void ScheduleSource(StereoCompositor& c)
        {
            if (!R23PixelDiagnosticsEnabled()) return;
            const ULONGLONG now = GetTickCount64();
            if (sourcePending || now - lastSourceScheduleMs < R23PixelIntervalMs ||
                !c.source_ || !c.device_ || !c.context_) return;
            UvRect uv{};
            if (!c.GetCapturedGameUv(uv)) return;
            if (!EnsureStage(c.device_, sourceStage, sourceFormat,
                    c.sourceFormat_, R23SourceSamples)) return;

            const float xs[4]{ 0.125f, 0.375f, 0.625f, 0.875f };
            const float ys[2]{ 0.35f, 0.65f };
            UINT index = 0;
            for (float yFrac : ys)
            {
                for (float xFrac : xs)
                {
                    const UINT sx = std::min(c.sourceWidth_ - 1,
                        static_cast<UINT>((uv.x + uv.w * xFrac) * c.sourceWidth_));
                    const UINT sy = std::min(c.sourceHeight_ - 1,
                        static_cast<UINT>((uv.y + uv.h * yFrac) * c.sourceHeight_));
                    D3D11_BOX box{ sx, sy, 0, sx + 1, sy + 1, 1 };
                    c.context_->CopySubresourceRegion(sourceStage, 0, index++, 0, 0,
                        c.source_, 0, &box);
                }
            }
            sourcePending = true;
            lastSourceScheduleMs = now;
            std::cout << "[R23 pixel] scheduled game-UV distributed source probe uv=["
                      << uv.x << "," << uv.y << "," << uv.w << "," << uv.h << "]\n";
        }

        void ScheduleProjection(
            StereoCompositor& c, std::uint32_t image,
            std::uint32_t sourceFrameId = 0,
            std::uint32_t sourcePoseSequence = 0,
            OutRunVrR23VerifiedBundle::SourceKind sourceKind =
                OutRunVrR23VerifiedBundle::SourceKind::None,
            const std::array<XrView, 2>* sourceViews = nullptr)
        {
            if (!R23PixelDiagnosticsEnabled()) return;
            const ULONGLONG now = GetTickCount64();
            if (projectionPending || now - lastProjectionScheduleMs < R23PixelIntervalMs ||
                image >= c.projection_.images.size() || !c.device_ || !c.context_) return;
            if (!EnsureStage(c.device_, projectionStage, projectionFormat,
                    c.projection_.format, 2 * R23ProjectionSamplesPerEye)) return;
            ID3D11Texture2D* texture = c.projection_.images[image].texture;
            if (!texture) return;

            for (UINT eye=0;eye<2;++eye)
            {
                UINT local=0;
                for(UINT iy=0; iy<R23ProjectionSamplesY; ++iy)
                {
                    const float yf=(static_cast<float>(iy)+1.0f)/
                        (static_cast<float>(R23ProjectionSamplesY)+1.0f);
                    for(UINT ix=0; ix<R23ProjectionSamplesX; ++ix)
                    {
                        const float xf=(static_cast<float>(ix)+1.0f)/
                            (static_cast<float>(R23ProjectionSamplesX)+1.0f);
                        const UINT sx=std::min(
                            c.projection_.width-1,
                            static_cast<UINT>(xf*c.projection_.width));
                        const UINT sy=std::min(
                            c.projection_.height-1,
                            static_cast<UINT>(yf*c.projection_.height));
                        D3D11_BOX box{sx,sy,0,sx+1,sy+1,1};
                        c.context_->CopySubresourceRegion(
                            projectionStage,0,
                            eye*R23ProjectionSamplesPerEye+local,
                            0,0,texture,
                            D3D11CalcSubresource(0,eye,1),&box);
                        ++local;
                    }
                }
            }

            projectionFrameId = sourceFrameId;
            projectionPoseSequence = sourcePoseSequence;
            projectionKind = sourceKind;
            projectionFinalReceiptSerial = 0;
            projectionFinalKnown = false;
            projectionFinalSubmitted = false;
            projectionViewMetadataValid = sourceViews != nullptr;
            if (sourceViews)
            {
                for (UINT eye=0; eye<2; ++eye)
                {
                    projectionViewPose[eye] = (*sourceViews)[eye].pose;
                    projectionViewFov[eye] = (*sourceViews)[eye].fov;
                }
            }
            projectionPending = true;
            lastProjectionScheduleMs = now;
        }

        void ScheduleTheater(StereoCompositor& c, std::uint32_t image)
        {
            if (!R23PixelDiagnosticsEnabled()) return;
            const ULONGLONG now = GetTickCount64();
            if (theaterPending || now - lastTheaterScheduleMs < R23PixelIntervalMs ||
                image >= c.theater_.images.size() || !c.device_ || !c.context_) return;
            if (!EnsureStage(c.device_, theaterStage, theaterFormat,
                    c.theater_.format, 1)) return;
            ID3D11Texture2D* texture = c.theater_.images[image].texture;
            if (!texture) return;
            const UINT sx = c.theater_.width / 2;
            const UINT sy = c.theater_.height / 2;
            D3D11_BOX box{ sx, sy, 0, sx + 1, sy + 1, 1 };
            c.context_->CopySubresourceRegion(theaterStage, 0, 0, 0, 0,
                texture, 0, &box);
            theaterFinalKnown = false;
            theaterFinalSubmitted = false;
            theaterPending = true;
            lastTheaterScheduleMs = now;
        }
    };

    R23AsyncPixelProbe R23Pixels{};

    CaptureStatus R23Capture(StereoCompositor& c, DWORD timeoutMs = 0,
        bool allowInitialWarmupWait = true)
    {
        // DirectGpuOnly is a gameplay source policy. Menus still need their
        // mono theater source; only explicit diagnostic isolation disables
        // Desktop Duplication globally.
        if (c.disableDesktopDuplication_)
            return {};
        if (!c.duplication_ && !c.captureRetry_.Ready(GetTickCount64()))
            return {};
        R23Pixels.TryConsume(c.context_);
        const HMONITOR monitorNow = c.CaptureWindowOwned()
            ? MonitorFromWindow(c.hwnd_, MONITOR_DEFAULTTONEAREST)
            : nullptr;
        if ((!c.duplication_ || !monitorNow || monitorNow != c.targetMonitor_) &&
            !c.BindCaptureOutput(false))
            return {};

        CaptureStatus status{};
        // A failed acquisition/release may leave a stale Desktop Duplication
        // frame; never present or publish that generation as fresh stereo.
        auto invalidateCaptureTransaction = [&]() {
            c.haveFrame_ = false;
            c.stereoSourceValid_ = false;
            c.DeferCaptureRecovery();
            status.available = false;
            status.fresh = false;
            status.accumulatedFrames = 0;
        };
        status.available = c.haveFrame_;
        status.lastPresentQpc = c.lastCapturePresentQpc_;
        status.lastPresentQpcLow = c.lastCapturePresentQpcLow_;
        RECT gameRect{};
        status.fullGameClientVisible =
            c.GetGameClientOutputRect(gameRect);

        // Only an already-bound duplication can reuse a previously copied
        // desktop surface. A newly reopened duplication must produce its first
        // desktop-present image before it can publish or reuse any pixels.
        const bool outputUnchanged = c.duplication_ != nullptr;
        DXGI_OUTDUPL_FRAME_INFO fi{};
        IDXGIResource* resource = nullptr;
        if (!c.duplication_)
            return status;

        const DWORD waitMs =
            (c.haveFrame_ || !allowInitialWarmupWait)
            ? timeoutMs : std::max<DWORD>(timeoutMs, 1000);
        const HRESULT hr =
            c.duplication_->AcquireNextFrame(waitMs, &fi, &resource);
        if (hr == DXGI_ERROR_WAIT_TIMEOUT)
        {
            ReleaseCom(resource);
            return status;
        }
        if (FAILED(hr) || !resource)
        {
            // Release an unexpected failure-returned COM resource. An
            // anomalous success without a resource still acquired a frame:
            // pair it with ReleaseFrame before rebuilding duplication.
            if (resource)
                resource->Release();
            if (SUCCEEDED(hr))
            {
                c.duplication_->ReleaseFrame();
                invalidateCaptureTransaction();
            }
            else if (c.TerminalCaptureFailure(hr))
            {
                invalidateCaptureTransaction();
            }
            else
            {
                // Unknown failures do not prove the duplication is dead, but
                // they do not authorize publication of its old desktop either.
                c.RevokeCapturePixels();
            }
            return {};
        }

        // Pointer-only DXGI events contain no desktop pixel updates.
        // Reuse the previously copied source instead of queuing a full-output
        // CopyResource and a redundant pixel probe. Do not infer freshness
        // from pointer movement or publish new classic SBS frame authority.
        // Release both acquired objects on this early-return path.
        const bool noFirstPixels = !c.haveFrame_ &&
            (fi.AccumulatedFrames == 0 || fi.LastPresentTime.QuadPart <= 0);
        if (noFirstPixels || OutRunVrDesktopCaptureReuse::CanSkipUnchangedPointerFrame(
                outputUnchanged, c.haveFrame_, c.sourceSrv_ != nullptr,
                fi.AccumulatedFrames, fi.LastPresentTime.QuadPart))
        {
            resource->Release();
            const HRESULT releaseHr = c.duplication_->ReleaseFrame();
            if (FAILED(releaseHr))
            {
                invalidateCaptureTransaction();
                return status;
            }
            status.available = !noFirstPixels;
            status.fresh = false;
            status.accumulatedFrames = 0;
            return status;
        }

        // DXGI dirty/move metadata is output-global and advisory. R35.3
        // already selects a classic SBS frame by completed Frame.v2 history,
        // LastPresentTime and QPC skew, then rechecks that exact frame.
        // Avoid two DXGI metadata round-trips and per-frame heap allocations
        // in the 72 Hz XR capture path; neither metadata list gates stereo.

        UvRect acquiredGameUv{};
        RECT acquiredGameClient{};
        bool acquiredGameClientFullyVisible = false;
        const bool acquiredGameUvValid = c.GetGameUv(
            acquiredGameUv, false, &acquiredGameClient,
            &acquiredGameClientFullyVisible);

        ID3D11Texture2D* texture = nullptr;
        const HRESULT qi = resource->QueryInterface(
            __uuidof(ID3D11Texture2D),
            reinterpret_cast<void**>(&texture));
        resource->Release();

        bool copied = false;
        if (SUCCEEDED(qi) && texture)
        {
            // Output Duplication preserves output texture extent/format for
            // its lifetime. After the first successfully copied image, the
            // subsequent 72/90/120-Hz captures need no per-frame texture
            // GetDesc driver call. A new duplication, source recreation,
            // output switch or missing SRV always takes the real GetDesc path.
            static OutRunVrDesktopCaptureDescriptor::Cache descriptorCache{};
            const OutRunVrDesktopCaptureDescriptor::Key key{
                reinterpret_cast<std::uintptr_t>(c.duplication_),
                c.sourceWidth_, c.sourceHeight_,
                static_cast<std::uint32_t>(c.sourceFormat_)
            };
            const bool reuseDescriptor = descriptorCache.CanReuse(
                outputUnchanged, c.haveFrame_,
                c.source_ != nullptr && c.sourceSrv_ != nullptr, key);
            bool sourceReady = reuseDescriptor;
            if (!reuseDescriptor)
            {
                D3D11_TEXTURE2D_DESC d{};
                texture->GetDesc(&d);
                sourceReady =
                    (d.Format == DXGI_FORMAT_B8G8R8A8_UNORM ||
                     d.Format == DXGI_FORMAT_R16G16B16A16_FLOAT) &&
                    c.EnsureSource(d);
            }
            if (sourceReady)
            {
                c.context_->CopyResource(c.source_, texture);
                copied = true;
                // Record only after the acquired texture was validated and
                // the copy submitted. Never cache failed source setup.
                if (!reuseDescriptor)
                    descriptorCache.Record({
                        reinterpret_cast<std::uintptr_t>(c.duplication_),
                        c.sourceWidth_, c.sourceHeight_,
                        static_cast<std::uint32_t>(c.sourceFormat_)
                    });
            }
            texture->Release();
        }
        const HRESULT releaseHr = c.duplication_->ReleaseFrame();
        if (FAILED(releaseHr))
        {
            // The copy is already queued, but cannot be declared a fresh
            // captured desktop frame when DXGI did not release ownership.
            invalidateCaptureTransaction();
            return status;
        }

        if (copied)
        {
            // These are new desktop pixels. Any prior SBS/mono receipt was
            // tied to the previous copied image and must be re-established
            // from Frame.v2/QPC before recovery theater may crop it.
            c.capturedLayoutKnown_ = false;
            c.capturedLayoutSbs_ = false;
            c.capturedLayoutPresentQpc_ = 0;
            c.capturedLayoutOutputGeneration_ = 0;
            c.capturedGameUvValid_ = acquiredGameUvValid;
            c.capturedGameOutputGeneration_ =
                c.captureOutputGeneration_;
            if (acquiredGameUvValid)
            {
                c.capturedGameUv_ = acquiredGameUv;
                c.capturedGameClient_ = acquiredGameClient;
                c.capturedGameClientFullyVisible_ =
                    acquiredGameClientFullyVisible;
            }
            else
            {
                c.capturedGameUv_ = {};
                c.capturedGameClient_ = {};
                c.capturedGameClientFullyVisible_ = false;
            }
            c.haveFrame_ = true;
            if (fi.LastPresentTime.QuadPart != 0)
            {
                c.lastCapturePresentQpc_ =
                    fi.LastPresentTime.QuadPart;
                c.lastCapturePresentQpcLow_ =
                    static_cast<std::uint32_t>(
                        fi.LastPresentTime.QuadPart);
            }
            status.available = true;
            status.fresh = fi.AccumulatedFrames > 0;
            status.lastPresentQpc =
                c.lastCapturePresentQpc_;
            status.lastPresentQpcLow =
                c.lastCapturePresentQpcLow_;
            status.accumulatedFrames = fi.AccumulatedFrames;
            status.fullGameClientVisible =
                c.capturedGameClientFullyVisible_;
            OutRunVrSbsCaptureOverride::PublishProductionCapture(
                c.source_, c.outputDesktop_, c.targetMonitor_,
                c.sdrWhiteScale_,
                fi.LastPresentTime.QuadPart, c.captureOutputGeneration_, c.hwnd_, c.gamePid_);
            R23Pixels.ScheduleSource(c);
        }
        return status;
    }

    CaptureStatus R23RefreshTheaterFallbackCapture(StereoCompositor& c)
    {
        ++R23TheaterRefreshAttempts;
        const CaptureStatus status = R23Capture(
            c, R23TheaterRefreshWaitMs, false);
        if (status.fresh)
            ++R23TheaterRefreshFresh;

        const ULONGLONG now = GetTickCount64();
        if (OutRunVrFileLoggingEnabled() &&
            (R23LastTheaterRefreshLogMs == 0 ||
             now - R23LastTheaterRefreshLogMs >= R23TheaterRefreshLogIntervalMs))
        {
            R23LastTheaterRefreshLogMs = now;
            const ULONGLONG publishedAt =
                OutRunVrSbsCaptureOverride::LastProductionPublishMs;
            const long long publishAgeMs = publishedAt && now >= publishedAt
                ? static_cast<long long>(now - publishedAt) : -1;
            std::cout
                << "[R23 mono] gameplay stereo pending: bounded Desktop Duplication refresh for theater-only fallback"
                << " attempts=" << R23TheaterRefreshAttempts
                << " fresh=" << R23TheaterRefreshFresh
                << " available=" << (status.available ? 1 : 0)
                << " captureQpc=" << status.lastPresentQpc
                << " publishAgeMs=" << publishAgeMs
                << " waitMs=" << R23TheaterRefreshWaitMs << "\n";
        }
        return status;
    }

    bool R23FrameUnchanged(RenderFrameReader& reader,
        const OutRunVR::SharedRenderFrameState& before)
    {
        OutRunVR::SharedRenderFrameState after{};
        return reader.ReadFrame(before.frameId, after) &&
            (after.flags & OutRunVR::RenderFramePresentInFlight) == 0 &&
            after.sequence == before.sequence &&
            after.clientPid == before.clientPid &&
            after.state == before.state && after.frameId == before.frameId &&
            after.sourcePoseSequence == before.sourcePoseSequence &&
            after.presentationMode == before.presentationMode &&
            after.presentQpc == before.presentQpc && after.flags == before.flags &&
            after.failureReason == before.failureReason &&
            after.backbufferWidth == before.backbufferWidth &&
            after.backbufferHeight == before.backbufferHeight &&
            std::memcmp(after.eye, before.eye, sizeof(before.eye)) == 0 &&
            std::memcmp(after.reserved, before.reserved, sizeof(before.reserved)) == 0;
    }


    bool R23SelectClassicFrameForCapture(
        RenderFrameReader& reader, const CaptureStatus& capture,
        std::uint32_t lastProcessedFrame,
        std::uint32_t requiredFlags,
        OutRunVR::SharedRenderFrameState& selected,
        std::int64_t maxSkewTicks)
    {
        selected = {};
        if (!capture.available || !capture.fresh ||
            !capture.fullGameClientVisible ||
            capture.lastPresentQpc <= 0)
            return false;

        // R35.3: DXGI Desktop Duplication dirty/move metadata is advisory.
        // Borderless D3D9Ex presents can advance LastPresentTime while the dirty
        // rectangles do not intersect the OutRun client. The frame ring gives
        // us a stronger correlation key: accept the capture only when a stable
        // completed SBS frame exists at/before this output Present and inside
        // maxSkewTicks. This prevents healthy stereo from collapsing into the
        // giant recovery theater solely because dirty metadata was incomplete.

        std::array<OutRunVR::SharedRenderFrameState,
            OutRunVR::RenderFrameRingSize> history{};
        std::size_t count = 0;
        if (!reader.ReadHistory(history, count))
            return false;

        bool found = false;
        std::int64_t bestPresentQpc = 0;
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto& frame = history[i];
            if ((frame.flags & OutRunVR::RenderFramePresentInFlight) != 0 ||
                (frame.flags & OutRunVR::RenderFrameDirectGpuTransport) != 0 ||
                frame.state != OutRunVR::StereoSbsActive ||
                !frame.frameId ||
                frame.frameId == lastProcessedFrame ||
                !frame.sourcePoseSequence ||
                (frame.flags & requiredFlags) != requiredFlags ||
                frame.presentQpc <= 0 ||
                frame.presentQpc > capture.lastPresentQpc)
                continue;

            const std::int64_t skew =
                capture.lastPresentQpc - frame.presentQpc;
            if (maxSkewTicks > 0 && skew > maxSkewTicks)
                continue;

            if (!found || frame.presentQpc > bestPresentQpc ||
                (frame.presentQpc == bestPresentQpc &&
                 frame.frameId > selected.frameId))
            {
                selected = frame;
                bestPresentQpc = frame.presentQpc;
                found = true;
            }
        }

        // The ring may advance while Desktop Duplication copies the output.
        // That is fine as long as the exact frameId chosen above is still
        // present and byte-for-byte stable. We no longer reject merely because
        // latestSlot moved to the next game frame.
        return found && R23FrameUnchanged(reader, selected);
    }

    bool R23ValidateDirectResourceSize(StereoCompositor& c,
        const OutRunVR::SharedRenderFrameState& frame,
        D3D11_TEXTURE2D_DESC& validatedDesc)
    {
        const std::uint32_t slot = frame.reserved[OutRunVR::RenderFrameDirectSlotIndex];
        const std::uint32_t width = frame.reserved[OutRunVR::RenderFrameDirectWidthIndex];
        const std::uint32_t height = frame.reserved[OutRunVR::RenderFrameDirectHeightIndex];
        const std::uint32_t generation =
            frame.reserved[OutRunVR::RenderFrameDirectGenerationIndex];
        const std::uint32_t runGeneration =
            frame.reserved[OutRunVR::RenderFrameRunGenerationIndex];
        const std::uint32_t leftHandle =
            frame.reserved[OutRunVR::RenderFrameDirectLeftHandleIndex];
        const std::uint32_t rightHandle =
            frame.reserved[OutRunVR::RenderFrameDirectRightHandleIndex];
        const DXGI_FORMAT declared = OutRunVrD3D9ExDirectPassthrough::ExpectedDeclaredFormat(
            frame.reserved[OutRunVR::RenderFrameDirectFormatIndex]);
        if (slot >= OutRunVR::RenderFrameRingSize || !width || !height ||
            width != frame.backbufferWidth || height != frame.backbufferHeight ||
            !generation || !runGeneration || !frame.clientPid ||
            !leftHandle || !rightHandle ||
            !c.directLeft_[slot] || !c.directRight_[slot] ||
            declared == DXGI_FORMAT_UNKNOWN || declared != c.directFormat_[slot])
            return false;

        auto& cached = R23DirectSlotDescriptors[slot];
        if (cached.valid &&
            cached.left == c.directLeft_[slot] &&
            cached.right == c.directRight_[slot] &&
            cached.leftHandle == leftHandle &&
            cached.rightHandle == rightHandle &&
            cached.generation == generation &&
            cached.runGeneration == runGeneration &&
            cached.gamePid == frame.clientPid &&
            cached.width == width && cached.height == height &&
            cached.format == c.directFormat_[slot])
        {
            validatedDesc = cached.validated;
            return true;
        }

        // Only an unrecognized producer resource pays the two COM GetDesc
        // calls. Never retain a failed descriptor or a stale entry after
        // another game run, shared handle or D3D device resource appears.
        cached = {};
        D3D11_TEXTURE2D_DESC l{}, r{};
        c.directLeft_[slot]->GetDesc(&l); c.directRight_[slot]->GetDesc(&r);
        // A single pair of descriptor reads now validates and supplies the
        // dimensions/format for the subsequent host-owned DirectGPU hold copy.
        // Keep the old staging checks on mip/array parity fail-closed.
        const bool valid =
            l.Width == width && l.Height == height &&
            r.Width == width && r.Height == height &&
            l.MipLevels == r.MipLevels && l.ArraySize == r.ArraySize &&
            l.Format == r.Format && l.Format == declared &&
            l.SampleDesc.Count == 1 && r.SampleDesc.Count == 1;
        if (valid)
        {
            validatedDesc = l;
            cached.left = c.directLeft_[slot];
            cached.right = c.directRight_[slot];
            cached.leftHandle = leftHandle;
            cached.rightHandle = rightHandle;
            cached.generation = generation;
            cached.runGeneration = runGeneration;
            cached.gamePid = frame.clientPid;
            cached.width = width;
            cached.height = height;
            cached.format = c.directFormat_[slot];
            cached.validated = l;
            cached.valid = true;
        }
        return valid;
    }

    void R23InvalidateDirect(StereoCompositor& c)
    {
        c.directFrameValid_ = false;
        c.directTransportReady_ = false;
        R23InvalidateDirectSlotDescriptors();
        R23InvalidateDirectHold();
    }

    // XR STOPPING ends the GPU-frame ownership epoch even if the game and its
    // shared D3D9Ex textures are still alive. Release only the two host-owned
    // hold copies, never the producer ring or an in-flight producer fence.
    // READY must stage fresh eyes before directFrameValid_ can become true.
    void R23RetireSessionDirectGpu(StereoCompositor& c) noexcept
    {
        R23InvalidateDirect(c);
        R23ReleaseDirectHoldResources();
    }

    bool R23CommitDirectAfterValidation(StereoCompositor& c,
        const OutRunVR::SharedRenderFrameState& frame)
    {
        D3D11_TEXTURE2D_DESC validatedDesc{};
        if (!c.PrepareDirectStereoSource(frame) ||
            !R23ValidateDirectResourceSize(c, frame, validatedDesc) ||
            !R23StageDirectHold(c, frame, validatedDesc))
        {
            R23InvalidateDirect(c);
            return false;
        }
        c.directTransportReady_ = true;
        c.directFrameValid_ = true;
        c.stereoSourceValid_ = false;
        return true;
    }

    bool R23CommitClassicAfterValidation(StereoCompositor& c)
    {
        c.directFrameValid_ = false;
        if (!c.CommitStereoSource()) return false;
        // A valid classic SBS source must never inherit DirectGPU hold identity.
        // Keep allocated hold textures for a cheap transient fallback/recovery.
        R23InvalidateDirectHold();
        c.stereoSourceValid_ = true;
        return true;
    }

    bool R23RenderProjection(StereoCompositor& c,
        const std::array<XrView, 2>& views,
        std::array<XrCompositionLayerProjectionView, 2>& pv,
        std::uint32_t sourceFrameId,
        std::uint32_t sourcePoseSequence)
    {
        R23Pixels.TryConsume(c.context_);
        if (!c.HasStereoSource()) return false;
        UvRect eyes[2]{};
        ID3D11ShaderResourceView* srv[2]{};
        DXGI_FORMAT fmt[2]{ DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_UNKNOWN };
        if (c.directFrameValid_ && R23DirectHold.valid &&
            R23DirectHold.srv[0] && R23DirectHold.srv[1])
        {
            eyes[0] = eyes[1] = { 0.f, 0.f, 1.f, 1.f };
            srv[0] = R23DirectHold.srv[0];
            srv[1] = R23DirectHold.srv[1];
            fmt[0] = fmt[1] = R23DirectHold.format;
        }
        else
        {
            UvRect whole{};
            if (!c.GetStereoSourceGameUv(whole, true)) return false;
            eyes[0] = { whole.x, whole.y, whole.w * 0.5f, whole.h };
            eyes[1] = { whole.x + whole.w * 0.5f, whole.y, whole.w * 0.5f, whole.h };
            srv[0] = srv[1] = c.stereoSourceSrv_;
            fmt[0] = fmt[1] = c.stereoSourceFormat_;
        }

        std::uint32_t image = 0;
        c.Acquire(c.projection_, image);
        if (image >= c.projection_.rtvs.size())
        {
            c.Release(c.projection_);
            return false;
        }
        // The adjacent right-eye draw replaces eye 0's RTV/SRV; it still
        // binds and draws independently and performs final resource cleanup.
        const bool deferFirstEyeUnbind =
            OutRunVrProjectionPair::CanDeferFirstEyeUnbind(
                0, 1, c.projection_.width, c.projection_.height,
                c.projection_.width, c.projection_.height);
        const bool firstEyeOk = c.RenderTo(
            c.projection_.rtvs[image][0], c.projection_.width,
            c.projection_.height, eyes[0], srv[0], fmt[0], 0,
            false, deferFirstEyeUnbind);
        // No graphics-context operations intervene between eye submissions.
        // If eye 0 failed (including Map), eye 1 uses the full state setup.
        const bool secondEyeOk = c.RenderTo(
            c.projection_.rtvs[image][1], c.projection_.width,
            c.projection_.height, eyes[1], srv[1], fmt[1], 1,
            OutRunVrProjectionPair::CanReuseCommonPipeline(
                firstEyeOk, 0, 1, c.projection_.width, c.projection_.height,
                c.projection_.width, c.projection_.height));
        // On a failed eye-1 Map the deferred eye-0 bindings still exist.
        // Always clear them before releasing the OpenXR swapchain image.
        if (deferFirstEyeUnbind && firstEyeOk && !secondEyeOk)
        {
            ID3D11ShaderResourceView* nullSrv = nullptr;
            c.context_->PSSetShaderResources(0, 1, &nullSrv);
            ID3D11RenderTargetView* nullRtv = nullptr;
            c.context_->OMSetRenderTargets(1, &nullRtv, nullptr);
        }
        const bool ok = firstEyeOk && secondEyeOk;
        if (ok)
        {
            const auto sourceKind = c.directFrameValid_
                ? OutRunVrR23VerifiedBundle::SourceKind::DirectGpu
                : OutRunVrR23VerifiedBundle::SourceKind::ClassicSbs;
            R23Pixels.ScheduleProjection(
                c, image, sourceFrameId, sourcePoseSequence,
                sourceKind, &views);
        }
        c.Release(c.projection_); // throws on release failure; never certify it
        if (!ok) return false;
        OutRunVrPrimaryProjection::Pixels<XrSwapchain>.CompletePair(c.projection_.handle);

        for (int eye = 0; eye < 2; ++eye)
        {
            pv[eye] = { XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW };
            pv[eye].pose = views[eye].pose;
            pv[eye].fov = views[eye].fov;
            pv[eye].subImage.swapchain = c.projection_.handle;
            pv[eye].subImage.imageRect.offset = { 0, 0 };
            pv[eye].subImage.imageRect.extent = {
                static_cast<int32_t>(c.projection_.width),
                static_cast<int32_t>(c.projection_.height) };
            pv[eye].subImage.imageArrayIndex = eye;
        }
        return true;
    }

    bool R23RenderWorldLockedMenuProjection(
        StereoCompositor& c, const std::array<XrView, 2>& views,
        const XrPosef& menuAnchor, std::uint32_t clientGameState,
        std::array<XrCompositionLayerProjectionView, 2>& pv)
    {
        R23Pixels.TryConsume(c.context_);
        if (!c.haveFrame_ || !c.sourceSrv_) return false;
        UvRect whole{};
        RECT capturedClient{};
        bool capturedClientFullyVisible = false;
        if (!c.GetCapturedGameUv(
                whole, false, &capturedClient, &capturedClientFullyVisible))
            return false;

        const UvRect capturedWholeBeforeLogicalCrop = whole;
        const auto logicalCanvasCrop =
            OutRunVrMenuAspect::PlanTopLeftLogicalCanvasCrop(
                clientGameState,
                static_cast<float>(c.projection_.width),
                static_cast<float>(c.projection_.height));
        const bool logicalCanvasCropApplied =
            capturedClientFullyVisible && logicalCanvasCrop.crop;
        if (logicalCanvasCropApplied)
        {
            const float baseWidth = whole.w;
            const float baseHeight = whole.h;
            whole.x += baseWidth * logicalCanvasCrop.offsetX;
            whole.y += baseHeight * logicalCanvasCrop.offsetY;
            whole.w = baseWidth * logicalCanvasCrop.width;
            whole.h = baseHeight * logicalCanvasCrop.height;
        }

        // Runtime proof for the final Quest pass. Keep this in the packaged
        // full-trace file rather than stdout only, and rate-limit it so menu
        // residency at 90/120 Hz cannot create another multi-GB trace.
        if (OutRunVrMenuAspect::IsTopLeftLogicalTheaterState(clientGameState))
        {
            static std::uint64_t logicalCanvasTraceHits = 0;
            const std::uint64_t hit = ++logicalCanvasTraceHits;
            if (OutRunVrFileLoggingEnabled() && (hit <= 32 || (hit & (hit - 1)) == 0))
            {
                std::ostringstream trace;
                trace
                    << "[VR TRACE MENU LOGICAL CANVAS FULL]"
                    << " hit=" << hit
                    << " state=" << clientGameState
                    << " eligible=1"
                    << " applied=" << (logicalCanvasCropApplied ? 1 : 0)
                    << " fullVisible=" << (capturedClientFullyVisible ? 1 : 0)
                    << " xrPhysical=" << c.projection_.width << 'x'
                    << c.projection_.height
                    << " desktopCapture=" << c.sourceWidth_ << 'x'
                    << c.sourceHeight_
                    << " logical=1920x1080"
                    << " client=" << capturedClient.left << ','
                    << capturedClient.top << ','
                    << capturedClient.right << ','
                    << capturedClient.bottom
                    << " inputUv=" << capturedWholeBeforeLogicalCrop.x << ','
                    << capturedWholeBeforeLogicalCrop.y << ','
                    << capturedWholeBeforeLogicalCrop.w << ','
                    << capturedWholeBeforeLogicalCrop.h
                    << " outputUv=" << whole.x << ',' << whole.y << ','
                    << whole.w << ',' << whole.h
                    << " cropRatio=" << logicalCanvasCrop.width << ','
                    << logicalCanvasCrop.height
                    << " authority=GAMESTATE_PLUS_XR_PHYSICAL_LOGICAL_CANVAS"
                    << "\n";
                OutRunVrEmitFullTrace(trace.str());
            }
        }

        // Issue #119: intersect the two eyes' tangent-plane FOV extents.
        // Mean eye edges can extend outside one real eye frustum and clip
        // car-selection/menu content. A shared valid overlap is projected
        // to both eyes; disjoint or invalid pairs retain mono fallback.
        const auto common = OutRunVrMenuAspect::PlanCommonFovTangents(
            views[0].fov.angleLeft, views[0].fov.angleRight,
            views[0].fov.angleDown, views[0].fov.angleUp,
            views[1].fov.angleLeft, views[1].fov.angleRight,
            views[1].fov.angleDown, views[1].fov.angleUp);
        if (!common.valid)
            return false;
        // OpenXR composition uses angular FOV, whereas menu placement uses
        // tangent extents. Reconstruct from the SAME intersected tangents
        // so the shared raster fits both eyes' actual visible FOV.
        XrFovf commonFov{};
        commonFov.angleLeft = std::atan(common.left);
        commonFov.angleRight = std::atan(common.right);
        commonFov.angleDown = std::atan(common.down);
        commonFov.angleUp = std::atan(common.up);
        const float clientWidth =
            static_cast<float>(capturedClient.right - capturedClient.left);
        const float clientHeight =
            static_cast<float>(capturedClient.bottom - capturedClient.top);
        const float clientAspect = logicalCanvasCropApplied
            ? logicalCanvasCrop.aspect
            : (clientWidth > 0.0f && clientHeight > 0.0f
                ? clientWidth / clientHeight : 16.0f / 9.0f);
        // GetGameUv() can clip an off-desktop window to the real capture
        // image. Use the sampled texture region's physical aspect for the
        // LOCAL-fixed menu, not the now-larger unclipped GetClientRect().
        // On a fully visible window this equals the original client aspect.
        // It is independent of the eye FOV and does not alter world/HUD.
        float sourceAspect = logicalCanvasCropApplied
            ? logicalCanvasCrop.aspect
            : OutRunVrMenuAspect::PlanCapturedAspect(
                c.sourceWidth_, c.sourceHeight_, whole.w, whole.h,
                clientAspect);
        float visibleOffsetX = 0.0f, visibleOffsetY = 0.0f;
        float visibleWidthScale = 1.0f, visibleHeightScale = 1.0f;

        // R84 title/main-menu letterboxing is an original game layout
        // contract (state 0x04/0x09), not a per-frame matte measurement:
        // crop its 4:3 authored source AND update the stereo optical
        // aspect together. Ferrari/selector content spans the wide
        // client and must stay uncropped in states 0x0A..0x0C.
        // The user can reverse the menu-only crop with
        // OUTRUN_VR_MENU_CENTER_4_3=0 or
        // OUTRUN_VR_MENU_NATIVE_ASPECT=1. Both eyes use one UV/clip.
        // A stale/partially captured client still uses the established
        // intersection and fragment placement safety checks.
        const bool gameConfiguredLetterbox =
            R23GameMenuIsLetterboxed(c.hwnd_);
        // A configured letterbox is not a verified pixel matte. Apply
        // this source-layout rule only to the exact title/main states;
        // car-select remains wide and no-crop overrides take precedence.
        constexpr bool imageMatteVerified = false;
        // Do not infer crop permission from an old title-menu INI setting
        // while the game has advanced into the fully authored wide Ferrari
        // selector. Resolve state and both manual A/B options as one source
        // contract before changing any captured UV or optical rectangle.
        bool requestedCrop = false;
        bool requestedNoCrop = false;
        // Roll back physical 4:3 normalization independently of the older
        // crop override, keeping every menu/car-selection pixel available.
        const char* nativeMenuAspect =
            std::getenv("OUTRUN_VR_MENU_NATIVE_ASPECT");
        const bool useNativeMenuAspect = nativeMenuAspect &&
            std::strcmp(nativeMenuAspect, "1") == 0;
        if (const char* overrideValue =
                std::getenv("OUTRUN_VR_MENU_CENTER_4_3"))
        {
            if (std::strcmp(overrideValue, "1") == 0)
                requestedCrop = true;
            else if (std::strcmp(overrideValue, "0") == 0)
                requestedNoCrop = true;
        }
        const bool wideVehicleSelector =
            OutRunVrMenuAspect::IsWideVehicleSelector(clientGameState);
        const bool cropCentered43 =
            OutRunVrMenuAspect::PlanStateSafeMenuCrop(
                clientGameState, gameConfiguredLetterbox,
                imageMatteVerified, requestedCrop,
                requestedNoCrop || useNativeMenuAspect);
        // Exact title/main-menu 4:3 content uses its own authored
        // reference optical plane. The selector keeps native wide aspect.
        // A partially off-output window retains fragment identity.
        // Both paths use one validated original client/UV intersection.
        // One physical HWND snapshot owns UV, output rect and authored aspect.
        const RECT& fullClient = capturedClient;
        const float authoredAspect =
            cropCentered43 ? 4.0f / 3.0f : clientAspect;
        const auto plan = logicalCanvasCropApplied
            ? (cropCentered43
                ? OutRunVrMenuAspect::PlanCenteredContent(
                    logicalCanvasCrop.aspect, authoredAspect)
                : OutRunVrMenuAspect::CropPlan{})
            : OutRunVrMenuAspect::PlanVisibleCenteredContent(
                static_cast<float>(fullClient.left),
                static_cast<float>(fullClient.top),
                static_cast<float>(fullClient.right),
                static_cast<float>(fullClient.bottom),
                static_cast<float>(c.sourceWidth_),
                static_cast<float>(c.sourceHeight_),
                whole.x, whole.y, whole.w, whole.h, authoredAspect);
        bool uncroppedTitleOrMainMenu = false;
        if (plan.crop)
        {
            const float previousWidth = whole.w;
            const float previousHeight = whole.h;
            whole.x += previousWidth * plan.offsetX;
            whole.w = previousWidth * plan.width;
            whole.y += previousHeight * plan.offsetY;
            whole.h = previousHeight * plan.height;
            // Render the captured fragment in the full authored 4:3
            // or vanilla client plane. Do not use fragment aspect to
            // project a new, larger menu. Both eyes share this placement.
            sourceAspect = OutRunVrMenuAspect::ProjectMenuCapturedAspect(
                sourceAspect, authoredAspect, true);
            visibleOffsetX = plan.visibleOffsetX;
            visibleOffsetY = plan.visibleOffsetY;
            visibleWidthScale = plan.visibleWidthScale;
            visibleHeightScale = plan.visibleHeightScale;
        }
        else
        {
            // Only the COMPLETE game client may be optically remapped.
            // The UV is deliberately unmodified: full-width car previews,
            // right-side choices and other non-matte sprites stay visible.
            // Clipped desktop windows retain existing fragment/fallback
            // geometry rather than being zoomed as a complete 4:3 image.
            const float sampledPixelsWide =
                static_cast<float>(c.sourceWidth_) * whole.w;
            const float sampledPixelsTall =
                static_cast<float>(c.sourceHeight_) * whole.h;
            const bool completeClient =
                clientWidth > 0.0f && clientHeight > 0.0f &&
                std::fabs(sampledPixelsWide - clientWidth) <= 1.0f &&
                std::fabs(sampledPixelsTall - clientHeight) <= 1.0f;
            sourceAspect = OutRunVrMenuAspect::PlanUncroppedAuthoredMenuAspect(
                sourceAspect, clientAspect, gameConfiguredLetterbox,
                completeClient, cropCentered43,
                useNativeMenuAspect || wideVehicleSelector,
                imageMatteVerified);
            // ClipClient already determined full visibility from the same
            // client snapshot/UV. Use that authoritative bit instead of the
            // old <=1px floating-point reconstruction, which can reject a
            // valid complete window under desktop/DPI scaling.
            uncroppedTitleOrMainMenu =
                OutRunVrMenuAspect::IsUncroppedTitleOrMainMenu(
                    clientGameState, capturedClientFullyVisible,
                    useNativeMenuAspect, wideVehicleSelector, false);
            // Regression: the old 4:3 assignment here stretched the
            // FULL uncropped 2496x2688 or 3440x1440 source in Quest3.
            // Only the plan.crop branch is allowed to change the UV and
            // corresponding physical aspect as one atomic decision.
            sourceAspect = OutRunVrMenuAspect::ProjectMenuCapturedAspect(
                sourceAspect, authoredAspect, false);
            // Source UV is still the COMPLETE client here. It must retain
            // the physical aspect of those actual captured pixels. Forcing
            // this 3440x1440/1920x1080 rectangle into a 4:3 optical quad
            // squeezed title/menu text even when the game had already
            // letterboxed its sprite content in the original backbuffer.
            // A verified 4:3 matte (or explicit A/B crop) is instead handled
            // by the PlanVisibleCenteredContent branch above: UV AND aspect
            // are changed together for BOTH eyes. Vehicle select is unchanged.
        }
        // The forward gaze ray is not at NDC (0,0) for asymmetric
        // projections. Center LOCAL-fixed menu content on the optical ray,
        // then preserve its physical aspect within BOTH clipped FOV margins.
        // Reject invalid/stale publications rather than stretching a menu.
        // Quest3 optical size regression: all front-end states now use
        // the maximum binocular-safe contained size (coverage=1.0).
        // No automatic 75/78% reduction for selector/exit/reset/unknown
        // states. OUTRUN_VR_MENU_OPTICAL_COVERAGE remains an explicit
        // diagnostic override if the user deliberately requests a smaller
        // display. The existing
        // tangent-space containment retains a uniform physical aspect,
        // optical centre, both-eye placement and clipped-fragment geometry.
        // Gameplay stereo HUD, F11 and desktop presentation are untouched.
        const float opticalCoverage =
            OutRunVrMenuAspect::ResolveMenuOpticalCoverageForState(
                std::getenv("OUTRUN_VR_MENU_OPTICAL_COVERAGE"),
                clientGameState, R23ConfiguredMenuScale);
        const auto requestedPlacement =
            OutRunVrMenuAspect::PlanOpticallyCenteredClip(
                common, sourceAspect, opticalCoverage);
        // Source dimensions may switch between desktop capture and XR.
        // Exact title/main 4:3 source cropping must NOT inherit the
        // ultrawide 3440x1440 optical-height cap: that silently shrinks
        // the corrected 4:3 menu again. The uncropped selector retains
        // reference-height stabilization during eye/backbuffer resizing.
        // The measured source aspect, UV and FOV containment are preserved.
        const auto placement = (cropCentered43 || logicalCanvasCropApplied ||
            uncroppedTitleOrMainMenu)
            ? requestedPlacement
            : OutRunVrMenuAspect::StabilizeMenuToReference3440x1440(
                common, requestedPlacement);
        if (!placement.valid)
            return false;

        static std::uint32_t lastMenuDecisionState = 0xFFFFFFFFu;
        static float lastMenuDecisionScale = -1.0f;
        if (OutRunVrFileLoggingEnabled() &&
            (lastMenuDecisionState != clientGameState ||
             lastMenuDecisionScale != R23ConfiguredMenuScale))
        {
            lastMenuDecisionState = clientGameState;
            lastMenuDecisionScale = R23ConfiguredMenuScale;
            // R23 is an independent x64 host TU; unlike the x86 game it
            // does not link spdlog. Keep this state-change diagnostic on
            // the host's existing std::cout logging transport.
            std::cout << "VR MENU ASPECT: state=" << clientGameState
                      << " fullVisible=" << (capturedClientFullyVisible ? 1 : 0)
                      << " uncroppedTitle=" << (uncroppedTitleOrMainMenu ? 1 : 0)
                      << " crop43=" << (cropCentered43 ? 1 : 0)
                      << " wideSelector=" << (wideVehicleSelector ? 1 : 0)
                      << " nativeAspect=" << (useNativeMenuAspect ? 1 : 0)
                      << " logicalCanvas=" << (logicalCanvasCropApplied ? 1 : 0)
                      << " logicalCrop=" << logicalCanvasCrop.width << ','
                      << logicalCanvasCrop.height
                      << " menuScale=" << R23ConfiguredMenuScale
                      << " sourceAspect=" << sourceAspect
                      << " uv=" << whole.x << ',' << whole.y
                      << ',' << whole.w << ',' << whole.h
                      << " placementHalf=" << placement.halfWidth
                      << ',' << placement.halfHeight << '\n';
        }
        const float visibleCenterX =
            placement.centerX + placement.halfWidth * visibleOffsetX;
        const float visibleCenterY =
            placement.centerY - placement.halfHeight * visibleOffsetY;
        const float visibleHalfWidth =
            placement.halfWidth * visibleWidthScale;
        const float visibleHalfHeight =
            placement.halfHeight * visibleHeightScale;
        const float sx[4]{
            visibleCenterX - visibleHalfWidth,
            visibleCenterX + visibleHalfWidth,
            visibleCenterX - visibleHalfWidth,
            visibleCenterX + visibleHalfWidth
        };
        const float sy[4]{
            visibleCenterY + visibleHalfHeight,
            visibleCenterY + visibleHalfHeight,
            visibleCenterY - visibleHalfHeight,
            visibleCenterY - visibleHalfHeight
        };
        float clip[4][4]{};
        for (int corner = 0; corner < 4; ++corner)
        {
            clip[corner][0] = sx[corner];
            clip[corner][1] = sy[corner];
            clip[corner][2] = 0.5f;
            clip[corner][3] = 1.0f;
        }

        std::uint32_t image = 0;
        c.Acquire(c.projection_, image);
        bool ok = image < c.projection_.rtvs.size();
        if (ok)
        {
            const bool leftOk = c.RenderMenuPlaneTo(
                c.projection_.rtvs[image][0],
                c.projection_.width, c.projection_.height,
                whole, c.sourceSrv_, c.sourceFormat_, clip);
            // Both eyes share the exact same world-locked LOCAL menu clip,
            // source and UV. Keep the old full-bind fallback if eye 0 failed.
            const auto secondEye = OutRunVrMenuPair::PlanSecondEye(
                leftOk, true, true, 0, 1,
                c.projection_.width, c.projection_.height,
                c.projection_.width, c.projection_.height);
            // Menu clips, UV and source are identical for both LOCAL-fixed
            // eyes. Render eye 0 once and copy that exact raster to eye 1.
            // This avoids an entire second full-screen menu shader pass and
            // its state binds on the 72/90/120-Hz XR menu capture path.
            // OpenXR projection images are 2-slice, single-mip D3D11 textures.
            // Keep the existing second-eye draw as a fail-closed fallback if
            // a runtime supplies anything outside that known layout.
            const bool copySecondEye =
                OutRunVrMenuProjectionCopy::CanCopyIdenticalEye(
                    leftOk, secondEye.reuseUniformsAndPipeline,
                    c.projection_.arraySize,
                    image < c.projection_.images.size() &&
                        c.projection_.images[image].texture != nullptr,
                    c.projection_.rtvs[image][1] != nullptr);
            if (copySecondEye)
            {
                ID3D11Texture2D* imageTexture =
                    c.projection_.images[image].texture;
                c.context_->CopySubresourceRegion(
                    imageTexture, D3D11CalcSubresource(0, 1, 1),
                    0, 0, 0, imageTexture,
                    D3D11CalcSubresource(0, 0, 1), nullptr);
                ok = true;
            }
            else
            {
                ok = leftOk && c.RenderMenuPlaneTo(
                    c.projection_.rtvs[image][1],
                    c.projection_.width, c.projection_.height,
                    whole, c.sourceSrv_, c.sourceFormat_, clip,
                    secondEye.reuseUniformsAndPipeline);
            }
        }
        if (ok) R23Pixels.ScheduleProjection(c, image);
        c.Release(c.projection_);
        if (!ok) return false;

        // R45: both eyes share the same LOCAL-space camera anchor (zero virtual
        // IPD), captured from the HMD center when entering a mono menu or when
        // a recenter/reference-space request is applied. R43 used identity LOCAL
        // pose, which was world-fixed but had nothing for F12 to update.
        for (int eye = 0; eye < 2; ++eye)
        {
            pv[eye] = { XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW };
            pv[eye].pose = menuAnchor;
            pv[eye].fov = commonFov;
            pv[eye].subImage.swapchain = c.projection_.handle;
            pv[eye].subImage.imageRect.offset = { 0, 0 };
            pv[eye].subImage.imageRect.extent = {
                static_cast<int32_t>(c.projection_.width),
                static_cast<int32_t>(c.projection_.height) };
            pv[eye].subImage.imageArrayIndex = eye;
        }
        return true;
    }

    bool R23PublishedMirrorUv(
        const StereoCompositor& c,
        const OutRunVR::SharedRenderFrameState& frame,
        UvRect& uv, RECT& outputRelativeRect) noexcept
    {
        uv = {};
        outputRelativeRect = {};
        if (!c.sourceWidth_ || !c.sourceHeight_ ||
            frame.clientPid == 0 || frame.clientPid != c.gamePid_ ||
            (frame.flags & OutRunVR::RenderFramePresentInFlight) != 0)
            return false;

        std::int32_t desktopLeft = 0, desktopTop = 0;
        const std::uint32_t leftBits =
            frame.reserved[OutRunVR::RenderFrameMirrorLeftIndex];
        const std::uint32_t topBits =
            frame.reserved[OutRunVR::RenderFrameMirrorTopIndex];
        std::memcpy(&desktopLeft, &leftBits, sizeof(desktopLeft));
        std::memcpy(&desktopTop, &topBits, sizeof(desktopTop));
        const std::uint32_t width =
            frame.reserved[OutRunVR::RenderFrameMirrorWidthIndex];
        const std::uint32_t height =
            frame.reserved[OutRunVR::RenderFrameMirrorHeightIndex];
        if (!width || !height || width > 16384u || height > 16384u)
            return false;

        const std::int64_t left =
            static_cast<std::int64_t>(desktopLeft) - c.outputDesktop_.left;
        const std::int64_t top =
            static_cast<std::int64_t>(desktopTop) - c.outputDesktop_.top;
        const std::int64_t right = left + width;
        const std::int64_t bottom = top + height;
        if (left < 0 || top < 0 ||
            right > static_cast<std::int64_t>(c.sourceWidth_) ||
            bottom > static_cast<std::int64_t>(c.sourceHeight_) ||
            right <= left || bottom <= top)
            return false;

        uv.x = static_cast<float>(left) / c.sourceWidth_;
        uv.y = static_cast<float>(top) / c.sourceHeight_;
        uv.w = static_cast<float>(width) / c.sourceWidth_;
        uv.h = static_cast<float>(height) / c.sourceHeight_;
        outputRelativeRect = {
            static_cast<LONG>(left), static_cast<LONG>(top),
            static_cast<LONG>(right), static_cast<LONG>(bottom)};
        return uv.w > 0.0f && uv.h > 0.0f &&
            uv.x >= 0.0f && uv.y >= 0.0f &&
            uv.x + uv.w <= 1.00001f && uv.y + uv.h <= 1.00001f;
    }

    // At MENU Present time, the copied desktop frame often precedes the
    // newest Frame.v2 Present QPC. Its metadata must not be correlated with
    // that older image, but the CURRENT game HWND is still authoritative for
    // pixel geometry. Re-sample the live Win32 client rectangle on the same
    // capture output instead of incorrectly treating the full 3440x1440
    // desktop as the game window. This does not borrow a stale frame HWND.
    bool R23LiveGameWindowUv(const StereoCompositor& c,
        UvRect& uv, RECT& outputRelativeRect) noexcept
    {
        uv = {};
        outputRelativeRect = {};
        if (!c.gamePid_ || !c.sourceWidth_ || !c.sourceHeight_)
            return false;
        const HWND hwnd = c.hwnd_;
        DWORD ownerPid = 0;
        if (!hwnd || !IsWindow(hwnd) ||
            !GetWindowThreadProcessId(hwnd, &ownerPid) ||
            ownerPid != c.gamePid_)
            return false;
        RECT client{};
        if (!GetClientRect(hwnd, &client) ||
            client.right <= client.left || client.bottom <= client.top)
            return false;
        POINT tl{client.left, client.top};
        POINT br{client.right, client.bottom};
        if (!ClientToScreen(hwnd, &tl) || !ClientToScreen(hwnd, &br))
            return false;
        const std::int64_t left =
            static_cast<std::int64_t>(tl.x) - c.outputDesktop_.left;
        const std::int64_t top =
            static_cast<std::int64_t>(tl.y) - c.outputDesktop_.top;
        const std::int64_t right =
            static_cast<std::int64_t>(br.x) - c.outputDesktop_.left;
        const std::int64_t bottom =
            static_cast<std::int64_t>(br.y) - c.outputDesktop_.top;
        const auto clipped = OutRunVrMenuCapture::ClipClient(
            left, top, right, bottom, c.sourceWidth_, c.sourceHeight_);
        // Partial and cross-monitor HWNDs must not convert an arbitrary
        // desktop slice into a full stretched LOCAL menu quad.
        if (!clipped.fullyVisible)
            return false;
        uv = {clipped.x, clipped.y, clipped.width, clipped.height};
        outputRelativeRect = {
            static_cast<LONG>(left), static_cast<LONG>(top),
            static_cast<LONG>(right), static_cast<LONG>(bottom)};
        return uv.w > 0.f && uv.h > 0.f;
    }

    bool R23TheaterFrameMatchesCapture(
        const StereoCompositor& c,
        const OutRunVR::SharedRenderFrameState& frame) noexcept
    {
        if (frame.presentationMode != OutRunVR::PresentationTheater ||
            (frame.flags & OutRunVR::RenderFramePresentInFlight) != 0 ||
            frame.presentQpc <= 0 || c.lastCapturePresentQpc_ <= 0 ||
            frame.presentQpc > c.lastCapturePresentQpc_)
            return false;

        static const std::int64_t maxSkewTicks = []() noexcept {
            LARGE_INTEGER frequency{};
            if (!QueryPerformanceFrequency(&frequency) ||
                frequency.QuadPart <= 0)
                return std::int64_t{0};
            // Same 100 ms correlation envelope used by the classic capture
            // selector. Menu frames have frameId=0, so QPC is their stable
            // cross-stream identity instead of the gameplay stereo frame ID.
            return frequency.QuadPart / 10;
        }();
        return maxSkewTicks > 0 &&
            c.lastCapturePresentQpc_ - frame.presentQpc <= maxSkewTicks;
    }

    // Used only while a first live menu still has to claim the fixed LOCAL
    // anchor. Geometry can use a newer HWND; the heading receipt may not use
    // a future Present or a fresh desktop showing old race/loading pixels.
    bool R23MenuCenterCaptureMatches(const StereoCompositor& c,
        const RenderFrameReader& reader,
        const OutRunVR::SharedRenderFrameState& current) noexcept
    {
        using Frame = OutRunVR::SharedRenderFrameState;
        constexpr auto run = OutRunVR::RenderFrameRunGenerationIndex;
        const auto ownsMenu = [&](const Frame& f) {
            return f.clientPid == current.clientPid && f.reserved[run] == current.reserved[run] &&
                f.state != OutRunVR::StereoSbsActive && f.failureReason != OutRunVR::StereoFailurePresentFailed &&
                R23TheaterFrameMatchesCapture(c, f);
        };
        if (current.presentQpc <= c.lastCapturePresentQpc_) return ownsMenu(current);
        if (c.lastCapturePresentQpc_ <= 0 || !current.reserved[run]) return false;

        // The game may already have presented the NEXT frame when DXGI
        // returns. Inspect the four-slot consistent snapshot. Do not skip a
        // newer race, failed/in-flight or different-owner record in favor of
        // a more distant menu. Equal-timestamp conflicting records fail closed.
        std::array<Frame, OutRunVR::RenderFrameRingSize> slots{};
        std::size_t count = 0;
        if (!reader.ReadHistory(slots, count)) return false;
        std::int64_t newest = 0;
        bool owned = false, sameSnapshot = false;
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto& f = slots[i];
            // R13/R7 publish a zero-time record on device reset without
            // changing the process generation. A real publication always stamps
            // Gameplay or Theater; ClaimRenderFrameRing's virgin slots have
            // no presentation mode, even when their PID/run already match.
            // Do not use sequence as an initialized bit: it can wrap to zero.
            // Slot numbers are not chronology: while this marker and a future
            // Present coexist, we cannot establish which side of the reset
            // owns delayed pixels. Keep showing the provisional LOCAL plane.
            if (f.presentQpc == 0 &&
                (f.presentationMode == OutRunVR::PresentationTheater ||
                 f.presentationMode == OutRunVR::PresentationGameplay) &&
                f.clientPid == current.clientPid && f.reserved[run] == current.reserved[run])
                return false;
            if (f.presentQpc == current.presentQpc && f.sequence == current.sequence &&
                f.clientPid == current.clientPid && f.reserved[run] == current.reserved[run] &&
                f.presentationMode == current.presentationMode && f.state == current.state &&
                f.flags == current.flags && f.failureReason == current.failureReason)
                sameSnapshot = true;
            if (f.presentQpc <= 0 || f.presentQpc > c.lastCapturePresentQpc_ ||
                f.presentQpc < newest) continue;
            owned = (f.presentQpc > newest || owned) && ownsMenu(f);
            newest = f.presentQpc;
        }
        return owned && sameSnapshot;
    }

    bool R23RenderTheater(StereoCompositor& c, XrSpace viewSpace,
        XrSpace localSpace, XrTime displayTime, XrCompositionLayerQuad& quad,
        bool sourceIsSbs,
        std::uint32_t clientGameState = 0xFFFFFFFFu,
        const OutRunVR::SharedRenderFrameState* mirrorFrame = nullptr)
    {
        R23Pixels.TryConsume(c.context_);
        if (!c.haveFrame_ || !c.sourceSrv_) return false;
        UvRect whole{};
        RECT capturedTheaterClient{};
        bool capturedTheaterFullyVisible = false;
        if (!c.GetCapturedGameUv(
                whole, false, &capturedTheaterClient,
                &capturedTheaterFullyVisible))
            return false;
        UvRect theaterUv = whole;
        bool publishedMirrorApplied = false;
        float publishedMirrorAspect = 0.0f;
        const bool publishedMirrorQpcMatched =
            !sourceIsSbs && mirrorFrame &&
            R23TheaterFrameMatchesCapture(c, *mirrorFrame);
        const bool publishedMirrorGeometryEligible =
            mirrorFrame &&
            OutRunVrMenuCapture::CanUsePublishedMirrorGeometry(
                sourceIsSbs, true,
                mirrorFrame->clientPid == c.gamePid_,
                (mirrorFrame->flags &
                    OutRunVR::RenderFramePresentInFlight) != 0);
        if (publishedMirrorGeometryEligible)
        {
            UvRect publishedUv{};
            RECT publishedRect{};
            if (R23PublishedMirrorUv(
                    c, *mirrorFrame, publishedUv, publishedRect))
            {
                theaterUv = publishedUv;
                capturedTheaterClient = publishedRect;
                capturedTheaterFullyVisible = true;
                publishedMirrorApplied = true;
                publishedMirrorAspect =
                    static_cast<float>(publishedRect.right - publishedRect.left) /
                    static_cast<float>(publishedRect.bottom - publishedRect.top);

                static std::uint64_t mirrorRectHits = 0;
                const auto hit = ++mirrorRectHits;
                if (OutRunVrFileLoggingEnabled() && (hit <= 32 || (hit & (hit - 1)) == 0))
                {
                    std::ostringstream trace;
                    trace
                        << "[VR TRACE MENU FRAME MIRROR RECT FULL]"
                        << " hit=" << hit
                        << " state=" << clientGameState
                        << " desktopRect="
                        << static_cast<std::int32_t>(
                            mirrorFrame->reserved[
                                OutRunVR::RenderFrameMirrorLeftIndex])
                        << ','
                        << static_cast<std::int32_t>(
                            mirrorFrame->reserved[
                                OutRunVR::RenderFrameMirrorTopIndex])
                        << ','
                        << mirrorFrame->reserved[
                            OutRunVR::RenderFrameMirrorWidthIndex]
                        << ','
                        << mirrorFrame->reserved[
                            OutRunVR::RenderFrameMirrorHeightIndex]
                        << " outputRect="
                        << publishedRect.left << ',' << publishedRect.top
                        << ',' << publishedRect.right << ','
                        << publishedRect.bottom
                        << " uv=" << theaterUv.x << ',' << theaterUv.y
                        << ',' << theaterUv.w << ',' << theaterUv.h
                        << " captureQpcMatch="
                        << (publishedMirrorQpcMatched ? 1 : 0)
                        << " authority=GAME_PUBLISHED_D3D9_HWND_CLIENT_RECT"
                        << "_GEOMETRY_INDEPENDENT_OF_CAPTURE_QPC\n";
                    OutRunVrEmitFullTrace(trace.str());
                }
            }
        }
        // The 2026-11-01 Quest trace proved that strict Present-QPC
        // matching alternated the menu geometry between the game's published
        // 2560x1440 mirror content rect and the full 3440x1440 HWND client.
        // Keep the completed same-process Frame.v2 mirror rect authoritative
        // across those small capture/PRESENT skews. Only fall back to the HWND
        // before usable published mirror metadata exists at all.
        bool liveMirrorApplied = false;
        if (!sourceIsSbs && !publishedMirrorApplied)
        {
            UvRect liveUv{};
            RECT liveRect{};
            if (R23LiveGameWindowUv(c, liveUv, liveRect))
            {
                const UvRect rawLiveUv = liveUv;
                const RECT rawLiveRect = liveRect;
                const float rawWidth =
                    static_cast<float>(rawLiveRect.right - rawLiveRect.left);
                const float rawHeight =
                    static_cast<float>(rawLiveRect.bottom - rawLiveRect.top);
                float liveAspect =
                    rawHeight > 0.0f ? rawWidth / rawHeight : 0.0f;
                bool normalizedFrontEndMirror = false;

                // Before the first completed Frame.v2 publication, the Win32
                // HWND may already cover the entire 3440x1440 monitor even
                // though the game-side mirror contract is the centered
                // 2560x1440 16:9 window at x=440. Quest 2026-11-02 logs showed
                // SYSTEM and START alternating between those two geometries.
                // Reconstruct the same 16:9 fit immediately for every explicit
                // front-end state so live-HWND fallback and later published
                // Frame.v2 geometry are identical. This changes only sampled
                // desktop pixels; OpenXR eye buffers and game rendering stay
                // untouched.
                if (clientGameState != 0xFFFFFFFFu &&
                    rawWidth > 0.0f && rawHeight > 0.0f)
                {
                    constexpr float frontEndMirrorAspect = 16.0f / 9.0f;
                    const auto fit =
                        OutRunVrMenuAspect::PlanCenteredContent(
                            liveAspect, frontEndMirrorAspect);
                    if (fit.crop)
                    {
                        const float baseWidth = liveUv.w;
                        const float baseHeight = liveUv.h;
                        liveUv.x += baseWidth * fit.offsetX;
                        liveUv.y += baseHeight * fit.offsetY;
                        liveUv.w = baseWidth * fit.width;
                        liveUv.h = baseHeight * fit.height;

                        RECT fittedRect{};
                        fittedRect.left = rawLiveRect.left +
                            static_cast<LONG>(std::lround(
                                rawWidth * fit.offsetX));
                        fittedRect.top = rawLiveRect.top +
                            static_cast<LONG>(std::lround(
                                rawHeight * fit.offsetY));
                        fittedRect.right = rawLiveRect.left +
                            static_cast<LONG>(std::lround(
                                rawWidth * (fit.offsetX + fit.width)));
                        fittedRect.bottom = rawLiveRect.top +
                            static_cast<LONG>(std::lround(
                                rawHeight * (fit.offsetY + fit.height)));
                        if (fittedRect.right > fittedRect.left &&
                            fittedRect.bottom > fittedRect.top)
                        {
                            liveRect = fittedRect;
                            liveAspect = fit.aspect;
                            normalizedFrontEndMirror = true;
                        }
                    }
                }

                theaterUv = liveUv;
                capturedTheaterClient = liveRect;
                capturedTheaterFullyVisible = true;
                publishedMirrorApplied = true;
                liveMirrorApplied = true;
                publishedMirrorAspect = liveAspect;
                static std::uint64_t liveWindowHits = 0;
                const auto hit = ++liveWindowHits;
                if (OutRunVrFileLoggingEnabled() && (hit <= 32 || (hit & (hit - 1)) == 0))
                {
                    std::ostringstream trace;
                    trace << "[VR TRACE MENU LIVE HWND RECT FULL]"
                        << " hit=" << hit
                        << " state=" << clientGameState
                        << " pid=" << c.gamePid_
                        << " rawClient=" << rawLiveRect.left << ','
                        << rawLiveRect.top << ',' << rawLiveRect.right << ','
                        << rawLiveRect.bottom
                        << " client=" << liveRect.left << ',' << liveRect.top
                        << ',' << liveRect.right << ',' << liveRect.bottom
                        << " rawUv=" << rawLiveUv.x << ',' << rawLiveUv.y
                        << ',' << rawLiveUv.w << ',' << rawLiveUv.h
                        << " uv=" << liveUv.x << ',' << liveUv.y
                        << ',' << liveUv.w << ',' << liveUv.h
                        << " normalized16x9="
                        << (normalizedFrontEndMirror ? 1 : 0)
                        << " authority="
                        << (normalizedFrontEndMirror
                            ? "CURRENT_SAME_PID_WIN32_CLIENT_RECT_CENTERED_16_9_FRONTEND_MIRROR"
                            : "CURRENT_SAME_PID_WIN32_CLIENT_RECT")
                        << "\n";
                    OutRunVrEmitFullTrace(trace.str());
                }
            }
            else if (clientGameState != 0xFFFFFFFFu)
            {
                // An unknown MENU HWND is not authority to render the
                // whole desktop. Skip this frame rather than alternate
                // between 4:3 menu and a stretched desktop capture.
                return false;
            }
        }
        bool authoredFourThreeApplied = false;
        if (!sourceIsSbs && publishedMirrorApplied &&
            (clientGameState == 0x04u || clientGameState == 0x09u))
        {
            constexpr float authoredAspect = 4.0f / 3.0f;
            const auto menuCrop =
                OutRunVrMenuAspect::PlanCenteredContent(
                    publishedMirrorAspect, authoredAspect);
            if (menuCrop.crop)
            {
                const float baseWidth = theaterUv.w;
                const float baseHeight = theaterUv.h;
                theaterUv.x += baseWidth * menuCrop.offsetX;
                theaterUv.y += baseHeight * menuCrop.offsetY;
                theaterUv.w = baseWidth * menuCrop.width;
                theaterUv.h = baseHeight * menuCrop.height;
                publishedMirrorAspect = authoredAspect;
                authoredFourThreeApplied = true;

                static std::uint64_t menu43Hits = 0;
                const auto hit = ++menu43Hits;
                if (OutRunVrFileLoggingEnabled() && (hit <= 32 || (hit & (hit - 1)) == 0))
                {
                    std::ostringstream trace;
                    trace
                        << "[VR TRACE MENU AUTHORED 4_3 FULL]"
                        << " hit=" << hit
                        << " state=" << clientGameState
                        << " uv=" << theaterUv.x << ',' << theaterUv.y
                        << ',' << theaterUv.w << ',' << theaterUv.h
                        << " aspect=" << publishedMirrorAspect
                        << " authority=ORIGINAL_TITLE_MENU_4_3_WITHIN_GAME_HWND\n";
                    OutRunVrEmitFullTrace(trace.str());
                }
            }
            else if (std::fabs(publishedMirrorAspect - authoredAspect) <= 0.001f)
            {
                publishedMirrorAspect = authoredAspect;
                authoredFourThreeApplied = true;
            }
        }

        // STATE_SUMO_FE (0x20) is a completed mixed 2D + 3D vehicle
        // composition. Quest 2026-11-01 23:17 proved that applying the old
        // 1920/2496 x 1080/2688 logical crop changed a valid
        // 440,0..3000,1440 mirror UV from 0.744186x1 to 0.572451x0.401786,
        // leaving the physical 3D car below the sampled source. Keep the
        // complete game-published mirror rectangle and change only LOCAL-quad
        // optical size. Never crop one ownership domain out of a mixed frame.
        const bool publishedLogicalCanvasApplied = false;
        if (!sourceIsSbs && publishedMirrorApplied &&
            clientGameState == 0x20u)
        {
            static std::uint64_t sumoCompositeHits = 0;
            const auto hit = ++sumoCompositeHits;
            if (OutRunVrFileLoggingEnabled() && (hit <= 32 || (hit & (hit - 1)) == 0))
            {
                std::ostringstream trace;
                trace
                    << "[VR TRACE SUMO WHOLE COMPOSITE FULL]"
                    << " hit=" << hit
                    << " state=" << clientGameState
                    << " client=" << capturedTheaterClient.left << ','
                    << capturedTheaterClient.top << ','
                    << capturedTheaterClient.right << ','
                    << capturedTheaterClient.bottom
                    << " outputUv=" << theaterUv.x << ',' << theaterUv.y
                    << ',' << theaterUv.w << ',' << theaterUv.h
                    << " aspect=" << publishedMirrorAspect
                    << " authority=COMPLETE_2D_3D_GAME_MIRROR_NO_LOGICAL_CROP\n";
                OutRunVrEmitFullTrace(trace.str());
            }
        }

        // Logical-canvas fallback remains only for pure 2D states admitted by
        // IsTopLeftLogicalTheaterState(). 0x20 is deliberately excluded above
        // and therefore keeps its whole mixed composition on both published
        // and live-HWND paths.
        const float fallbackPhysicalWidth =
            static_cast<float>(c.projection_.width);
        const float fallbackPhysicalHeight =
            static_cast<float>(c.projection_.height);
        const auto logicalCanvasCrop =
            !sourceIsSbs && !publishedMirrorApplied
            ? OutRunVrMenuAspect::PlanTopLeftLogicalCaptureUv(
                clientGameState,
                static_cast<float>(capturedTheaterClient.left),
                static_cast<float>(capturedTheaterClient.top),
                static_cast<float>(capturedTheaterClient.right),
                static_cast<float>(capturedTheaterClient.bottom),
                static_cast<float>(c.sourceWidth_),
                static_cast<float>(c.sourceHeight_),
                fallbackPhysicalWidth, fallbackPhysicalHeight,
                1920.f, 1080.f, false)
            : OutRunVrMenuAspect::LogicalCanvasCapturePlan{};
        const bool fallbackLogicalCanvasApplied =
            !sourceIsSbs && !publishedMirrorApplied && logicalCanvasCrop.crop;
        const bool logicalCanvasCropApplied =
            publishedLogicalCanvasApplied || fallbackLogicalCanvasApplied;
        if (fallbackLogicalCanvasApplied)
        {
            theaterUv.x = logicalCanvasCrop.x;
            theaterUv.y = logicalCanvasCrop.y;
            theaterUv.w = logicalCanvasCrop.width;
            theaterUv.h = logicalCanvasCrop.height;

            static std::uint64_t menuQuadLogicalHits = 0;
            const auto hit = ++menuQuadLogicalHits;
            if (OutRunVrFileLoggingEnabled() && (hit <= 32 || (hit & (hit - 1)) == 0))
            {
                std::ostringstream trace;
                trace
                    << "[VR TRACE MENU QUAD LOGICAL CANVAS FULL]"
                    << " hit=" << hit
                    << " state=" << clientGameState
                    << " applied=1 fullClientVisible="
                    << (capturedTheaterFullyVisible ? 1 : 0)
                    << " logicalRectVisible=1"
                    << " xrPhysical=" << c.projection_.width << 'x'
                    << c.projection_.height
                    << " desktopCapture=" << c.sourceWidth_ << 'x'
                    << c.sourceHeight_
                    << " client=" << capturedTheaterClient.left << ','
                    << capturedTheaterClient.top << ','
                    << capturedTheaterClient.right << ','
                    << capturedTheaterClient.bottom
                    << " logical=1920x1080"
                    << " inputUv=" << whole.x << ',' << whole.y << ','
                    << whole.w << ',' << whole.h
                    << " outputUv=" << theaterUv.x << ',' << theaterUv.y
                    << ',' << theaterUv.w << ',' << theaterUv.h
                    << " fitPixels="
                    << theaterUv.x * c.sourceWidth_ << ','
                    << theaterUv.y * c.sourceHeight_ << ','
                    << theaterUv.w * c.sourceWidth_ << ','
                    << theaterUv.h * c.sourceHeight_
                    << " physicalReceipt=0"
                    << " authority=LOGICAL_CANVAS_CAPTURE_SOURCE_RECT"
                    << "\n";
                OutRunVrEmitFullTrace(trace.str());
            }
        }
        // The published-Frame.v2 path above crops exact TITLE/MENU 4:3.
        // Its fully visible desktop fallback must use the same authored
        // content aspect, even when the QPC match missed this Present.
        // Do not turn the SUMO_FE (0x20) car selector into a 4:3 crop.
        if (OutRunVrMenuAspect::ShouldCropFallbackTitleMenu(
                clientGameState, sourceIsSbs, publishedMirrorApplied,
                capturedTheaterFullyVisible))
        {
            const float fallbackSourceAspect = fallbackLogicalCanvasApplied
                ? logicalCanvasCrop.aspect
                : OutRunVrMenuAspect::PlanCapturedAspect(
                    c.sourceWidth_, c.sourceHeight_,
                    theaterUv.w, theaterUv.h, 16.f / 9.f);
            constexpr float titleAspect = 4.f / 3.f;
            const auto fallbackAuthor43 =
                OutRunVrMenuAspect::PlanCenteredContent(
                    fallbackSourceAspect, titleAspect);
            if (fallbackAuthor43.crop)
            {
                const float baseWidth = theaterUv.w;
                const float baseHeight = theaterUv.h;
                theaterUv.x += baseWidth * fallbackAuthor43.offsetX;
                theaterUv.y += baseHeight * fallbackAuthor43.offsetY;
                theaterUv.w = baseWidth * fallbackAuthor43.width;
                theaterUv.h = baseHeight * fallbackAuthor43.height;
            }
            authoredFourThreeApplied =
                fallbackAuthor43.crop ||
                std::fabs(fallbackSourceAspect - titleAspect) <= 0.001f;
        }
        if (sourceIsSbs)
            theaterUv.w *= 0.5f;
        if (theaterUv.w <= 0.0f || theaterUv.h <= 0.0f)
            return false;
        std::uint32_t image = 0;
        c.Acquire(c.theater_, image);
        // A waited image must be released even if its view cannot be
        // rendered. Never turn an unusable release into a menu receipt.
        if (image >= c.theater_.rtvs.size() || !c.theater_.rtvs[image][0])
        {
            c.Release(c.theater_);
            return false;
        }
        const bool ok = c.RenderTo(c.theater_.rtvs[image][0], c.theater_.width,
            c.theater_.height, theaterUv, c.sourceSrv_, c.sourceFormat_);
        if (ok) R23Pixels.ScheduleTheater(c, image);
        c.Release(c.theater_);
        if (!ok || !c.EnsureTheaterAnchor(viewSpace, localSpace, displayTime)) return false;

        quad = { XR_TYPE_COMPOSITION_LAYER_QUAD };
        quad.space = localSpace;
        quad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
        quad.pose = c.theaterAnchor_;
        quad.subImage.swapchain = c.theater_.handle;
        quad.subImage.imageRect.offset = { 0, 0 };
        quad.subImage.imageRect.extent = {
            static_cast<int32_t>(c.theater_.width), static_cast<int32_t>(c.theater_.height) };
        const float theaterWidth = static_cast<float>(
            capturedTheaterClient.right - capturedTheaterClient.left);
        const float theaterHeight = static_cast<float>(
            capturedTheaterClient.bottom - capturedTheaterClient.top);
        const float aspect = authoredFourThreeApplied
            ? 4.f / 3.f
            : (publishedMirrorApplied
            ? publishedMirrorAspect
            : (logicalCanvasCropApplied
                ? logicalCanvasCrop.aspect
                : (theaterWidth > 0.0f && theaterHeight > 0.0f
                ? theaterWidth / theaterHeight *
                    (sourceIsSbs ? 0.5f : 1.0f)
                : 16.f / 9.f)));

        // This is the LIVE menu submission path. The old world-locked menu
        // projection helper is no longer called by the front-end loop, so
        // MenuScale must be applied here rather than merely cached/validated.
        // Scale width and height uniformly to preserve the captured source
        // aspect. Gameplay SBS recovery keeps its established 2m theater.
        const float theaterScale = !sourceIsSbs &&
            clientGameState != 0xFFFFFFFFu
            ? OutRunVrMenuAspect::ResolveMenuOpticalCoverageForState(
                std::getenv("OUTRUN_VR_MENU_OPTICAL_COVERAGE"),
                clientGameState, R23ConfiguredMenuScale)
            : 1.0f;
        quad.size.width = 2.f * theaterScale;
        quad.size.height = quad.size.width / aspect;

        // Unlike the LOCAL-fixed 4:3 menu path, the mono recovery theater
        // formerly stretched and recentred an off-output game window's
        // surviving capture to the whole original client. Keep its real
        // authored pixel density and place the fragment relative to the
        // original theater anchor in LOCAL space, so F12/recenter rotates
        // the offset together with the recovered picture.
        // Game SBS uses a different split seam; its established safe
        // fallback is unchanged.
        if (!sourceIsSbs &&
            !publishedMirrorApplied &&
            !authoredFourThreeApplied &&
            !logicalCanvasCropApplied)
        {
            const RECT& clientOnOutput = capturedTheaterClient;
            const auto fragment =
                OutRunVrMenuAspect::PlanVisibleMonoTheaterFragment(
                    static_cast<float>(clientOnOutput.left),
                    static_cast<float>(clientOnOutput.top),
                    static_cast<float>(clientOnOutput.right),
                    static_cast<float>(clientOnOutput.bottom),
                    static_cast<float>(c.sourceWidth_),
                    static_cast<float>(c.sourceHeight_),
                    whole.x, whole.y, whole.w, whole.h);
            if (fragment.valid && fragment.partial)
            {
                quad.size.width = fragment.quadWidth;
                quad.size.height = fragment.quadHeight;
                const XrVector3f offset = RotateVector(
                    quad.pose.orientation,
                    { fragment.offsetRight, fragment.offsetUp, 0.f });
                quad.pose.position.x += offset.x;
                quad.pose.position.y += offset.y;
                quad.pose.position.z += offset.z;
            }
        }
        return true;
    }

    void R23CopyMatchedViews(const OutRunVR::SharedRenderFrameState& frame,
        std::array<XrView, 2>& matchedViews)
    {
        for (int eye = 0; eye < 2; ++eye)
        {
            matchedViews[eye] = { XR_TYPE_VIEW };
            matchedViews[eye].pose.orientation = {
                frame.eye[eye].orientation[0], frame.eye[eye].orientation[1],
                frame.eye[eye].orientation[2], frame.eye[eye].orientation[3] };
            matchedViews[eye].pose.position = {
                frame.eye[eye].position[0], frame.eye[eye].position[1], frame.eye[eye].position[2] };
            matchedViews[eye].fov = {
                frame.eye[eye].fov.angleLeft, frame.eye[eye].fov.angleRight,
                frame.eye[eye].fov.angleUp, frame.eye[eye].fov.angleDown };
        }
    }

    int R35ReadEnvInt(const char* name, int fallback) noexcept
    {
        const char* value = std::getenv(name);
        if (!value || !*value)
            return fallback;
        char* end = nullptr;
        const long parsed = std::strtol(value, &end, 10);
        return end && end != value ? static_cast<int>(parsed) : fallback;
    }

    float R35ReadEnvFloat(const char* name, float fallback) noexcept
    {
        const char* value = std::getenv(name);
        if (!value || !*value)
            return fallback;
        char* end = nullptr;
        const float parsed = std::strtof(value, &end);
        return end && end != value && std::isfinite(parsed)
            ? parsed : fallback;
    }

    class R35CadenceHost
    {
    public:
        struct Request
        {
            std::uint32_t id = 0;
            bool issued = false;
        };

        R35CadenceHost(int mode, float targetHz, float maxRenderHz,
            std::uint32_t timeoutMs, float requestedRefreshHz)
            : mode_(std::clamp(mode, 0, 2)),
              configuredTargetHz_(std::clamp(targetHz, 0.0f, 120.0f)),
              maxRenderHz_(std::clamp(maxRenderHz, 60.0f, 120.0f)),
              timeoutMs_(std::clamp<std::uint32_t>(timeoutMs, 5u, 100u)),
              requestedRefreshHz_(std::max(0.0f, requestedRefreshHz))
        {
            if (mode_ == 0)
                return;

            hostMapping_ = CreateFileMappingW(
                INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                static_cast<DWORD>(sizeof(OutRunVR::CadenceV1::HostState)),
                OutRunVR::CadenceV1::HostStateName);
            if (!hostMapping_)
                throw std::runtime_error("CreateFileMappingW Cadence.v1 host failed");
            host_ = static_cast<OutRunVR::CadenceV1::HostState*>(
                MapViewOfFile(hostMapping_, FILE_MAP_ALL_ACCESS, 0, 0,
                    sizeof(OutRunVR::CadenceV1::HostState)));
            if (!host_)
                throw std::runtime_error("MapViewOfFile Cadence.v1 host failed");

            requestEvent_ = CreateEventW(
                nullptr, FALSE, FALSE, OutRunVR::CadenceV1::RequestEventName);
            presentedEvent_ = CreateEventW(
                nullptr, FALSE, FALSE, OutRunVR::CadenceV1::PresentedEventName);
            if (!requestEvent_ || !presentedEvent_)
                throw std::runtime_error("CreateEventW Cadence.v1 failed");

            std::memset(host_, 0, sizeof(*host_));
            host_->version = OutRunVR::CadenceV1::ProtocolVersion;
            host_->structSize = sizeof(*host_);
            host_->hostPid = GetCurrentProcessId();
            MemoryBarrier();
            host_->magic = OutRunVR::CadenceV1::HostMagic;
            Publish();
        }

        ~R35CadenceHost()
        {
            if (host_)
            {
                running_ = false;
                enabled_ = false;
                Publish();
                UnmapViewOfFile(host_);
            }
            if (client_)
                UnmapViewOfFile(client_);
            if (clientMapping_)
                CloseHandle(clientMapping_);
            if (requestEvent_)
                CloseHandle(requestEvent_);
            if (presentedEvent_)
                CloseHandle(presentedEvent_);
            if (hostMapping_)
                CloseHandle(hostMapping_);
        }

        bool Enabled() const noexcept { return mode_ != 0 && enabled_; }
        int Mode() const noexcept { return mode_; }
        float TargetHz() const noexcept { return sessionEpoch_.activeRenderHz; }
        std::uint32_t TimeoutMs() const noexcept { return timeoutMs_; }

        void SetRunning(bool running) noexcept
        {
            // Session stop/restart invalidates both XR display-time phase and
            // the previous runtime's refresh estimate. Leave requestId_
            // monotonic so late game completions cannot match a new request.
            sessionEpoch_.OnRunningTransition(running_, running);
            running_ = running;
            enabled_ = mode_ != 0;
            Publish();
        }

        static float QuantizeRuntimeHz(double hz) noexcept
        {
            constexpr float modes[]{ 60.0f, 72.0f, 80.0f, 90.0f, 120.0f };
            float best = modes[0];
            double bestError = std::fabs(hz - static_cast<double>(best));
            for (float mode : modes)
            {
                const double error =
                    std::fabs(hz - static_cast<double>(mode));
                if (error < bestError)
                {
                    best = mode;
                    bestError = error;
                }
            }
            return bestError <= 4.0 ? best :
                static_cast<float>(std::clamp(hz, 60.0, 120.0));
        }

        void UpdateActiveRenderHz() noexcept
        {
            float desired = configuredTargetHz_ > 0.0f
                ? configuredTargetHz_
                : QuantizeRuntimeHz(sessionEpoch_.actualXrHz);
            desired = std::min(desired, maxRenderHz_);
            if (desired <= 0.0f || !std::isfinite(desired))
                return;

            if (sessionEpoch_.activeRenderHz <= 0.0f)
            {
                sessionEpoch_.activeRenderHz = desired;
                sessionEpoch_.nextRequestDisplayTime = 0;
                return;
            }

            if (std::fabs(sessionEpoch_.activeRenderHz - desired) < 0.5f)
            {
                sessionEpoch_.pendingRenderHz = 0.0f;
                sessionEpoch_.pendingRenderHzSamples = 0;
                return;
            }

            if (std::fabs(sessionEpoch_.pendingRenderHz - desired) < 0.5f)
                ++sessionEpoch_.pendingRenderHzSamples;
            else
            {
                sessionEpoch_.pendingRenderHz = desired;
                sessionEpoch_.pendingRenderHzSamples = 1;
            }

            // About a quarter second at common Quest rates. This filters
            // xrWaitFrame period noise but still follows a deliberate VD
            // 72/80/90/120 Hz mode switch quickly.
            if (sessionEpoch_.pendingRenderHzSamples >= 20)
            {
                sessionEpoch_.activeRenderHz = sessionEpoch_.pendingRenderHz;
                sessionEpoch_.pendingRenderHz = 0.0f;
                sessionEpoch_.pendingRenderHzSamples = 0;
                sessionEpoch_.nextRequestDisplayTime = 0;
                if (OutRunVrFileLoggingEnabled())
                    std::cout
                    << "[R36 cadence] activeRenderHz=" << sessionEpoch_.activeRenderHz
                    << " actualXrHz=" << sessionEpoch_.actualXrHz
                    << " maxRenderHz=" << maxRenderHz_
                    << " policy="
                    << (configuredTargetHz_ > 0.0f ? "fixed" : "auto-native")
                    << "\n";
            }
        }

        Request IssueIfDue(const XrFrameState& frame,
            std::uint32_t poseSequence) noexcept
        {
            ++intervalXrFrames_;
            ObserveRuntimeRefresh(frame.predictedDisplayPeriod);
            UpdateActiveRenderHz();
            if (!Enabled() || !running_ ||
                frame.predictedDisplayPeriod <= 0 ||
                frame.predictedDisplayTime <= 0 ||
                sessionEpoch_.activeRenderHz <= 0.0f)
                return { requestId_, false };

            // In Auto mode, if the cap permits the runtime's native mode,
            // release exactly one game render per xrWaitFrame. This avoids
            // 60->90 3:2 cadence and the accumulated rounding drift of an
            // independently generated target timeline.
            const float nativeHz = QuantizeRuntimeHz(sessionEpoch_.actualXrHz);
            const bool nativeOneToOne =
                configuredTargetHz_ <= 0.0f &&
                maxRenderHz_ + 0.5f >= nativeHz &&
                std::fabs(sessionEpoch_.activeRenderHz - nativeHz) < 0.5f;

            if (!nativeOneToOne)
            {
                const XrTime targetPeriod = static_cast<XrTime>(
                    std::llround(1000000000.0 /
                        static_cast<double>(sessionEpoch_.activeRenderHz)));
                const auto decision = OutRunVR::CadenceSchedule::Advance(
                    frame.predictedDisplayTime, targetPeriod,
                    sessionEpoch_.nextRequestDisplayTime);
                sessionEpoch_.nextRequestDisplayTime = decision.nextDisplayTime;
                if (!decision.issue)
                    return { requestId_, false };
            }

            if (++requestId_ == 0)
                ++requestId_;
            poseSequence_ = poseSequence;
            predictedDisplayTime_ = frame.predictedDisplayTime;
            predictedDisplayPeriod_ = frame.predictedDisplayPeriod;
            LARGE_INTEGER now{};
            QueryPerformanceCounter(&now);
            requestQpc_ = now.QuadPart;
            // A prior frame's late auto-reset completion must not wake this
            // new request; reset before the new ID is made visible to the game.
            if (mode_ >= 2)
                ResetEvent(presentedEvent_);
            Publish();
            SetEvent(requestEvent_);
            ++intervalRequests_;
            return { requestId_, true };
        }

        double WaitForPresented(const Request& request,
            const XrFrameState& frame) noexcept
        {
            if (mode_ < 2 || !request.issued || !request.id)
                return 0.0;

            OutRunVR::CadenceV1::ClientState client{};
            if (ReadClient(client) &&
                client.presentedRequestId == request.id)
                return 0.0;

            const double periodMs = frame.predictedDisplayPeriod > 0
                ? static_cast<double>(frame.predictedDisplayPeriod) / 1000000.0
                : 0.0;
            const DWORD budgetMs = static_cast<DWORD>(std::clamp(
                periodMs > 0.0 ? periodMs * 0.65 : 2.0,
                1.0, static_cast<double>(timeoutMs_)));

            LARGE_INTEGER start{}, end{}, frequency{};
            QueryPerformanceCounter(&start);
            QueryPerformanceFrequency(&frequency);
            // The event has no request ID and may signal for an older frame.
            // Keep waiting only within this frame's original deadline, and
            // accept exclusively the sequence-validated matching client ID.
            const bool matched = OutRunVR::CadenceWait::AwaitPresented(
                budgetMs,
                [this, &client, request]() noexcept {
                    return ReadClient(client) &&
                        client.presentedRequestId == request.id;
                },
                [this](std::uint32_t remainingMs) noexcept {
                    return WaitForSingleObject(
                        presentedEvent_, remainingMs) == WAIT_OBJECT_0;
                },
                []() noexcept -> std::uint64_t {
                    using namespace std::chrono;
                    return static_cast<std::uint64_t>(
                        duration_cast<milliseconds>(
                            steady_clock::now().time_since_epoch()).count());
                });
            QueryPerformanceCounter(&end);
            const double waitedMs =
                frequency.QuadPart > 0 && end.QuadPart >= start.QuadPart
                ? static_cast<double>(end.QuadPart - start.QuadPart) *
                    1000.0 / static_cast<double>(frequency.QuadPart)
                : 0.0;

            ++intervalSerialWaitCount_;
            intervalSerialWaitMs_ += waitedMs;
            intervalSerialWaitMaxMs_ =
                std::max(intervalSerialWaitMaxMs_, waitedMs);

            if (matched)
                ++intervalSerializedMatches_;
            else
                ++intervalSerialTimeouts_;
            return waitedMs;
        }

        void NoteFrame(bool freshProjection, bool cachedProjection,
            bool layerReady, std::uint32_t candidateRequestId) noexcept
        {
            if (freshProjection)
                ++intervalFresh_;
            else if (cachedProjection)
                ++intervalCached_;
            else if (!layerReady)
                ++intervalNoLayer_;
            else
                ++intervalOtherLayer_;

            lastCandidateRequestId_ = candidateRequestId;
            if (candidateRequestId)
            {
                ++intervalTaggedCandidates_;
                if (candidateRequestId == requestId_)
                    ++intervalLatestRequestMatches_;
            }
        }

        void AppendAndReset(std::ostringstream& out)
        {
            OutRunVR::CadenceV1::ClientState client{};
            const bool haveClient = ReadClient(client);
            const double ratio = sessionEpoch_.activeRenderHz > 0.0f
                ? sessionEpoch_.actualXrHz / static_cast<double>(sessionEpoch_.activeRenderHz) : 0.0;
            const double nearestInteger = std::round(ratio);
            const bool integerCadence = ratio >= 1.0 &&
                nearestInteger >= 1.0 &&
                std::fabs(ratio - nearestInteger) <= 0.02;
            out << " cadence={mode:" << mode_
                << ",configuredTargetHz:" << configuredTargetHz_
                << ",maxRenderHz:" << maxRenderHz_
                << ",activeRenderHz:" << sessionEpoch_.activeRenderHz
                << ",requestedRefreshHz:" << requestedRefreshHz_
                << ",actualXrHz:" << sessionEpoch_.actualXrHz
                << ",xrPeriodMs:" << sessionEpoch_.actualDisplayPeriodMs
                << ",xrGameRatio:" << ratio
                << ",ratioKind:" << (integerCadence ? "integer" : "fractional")
                << ",xr:" << intervalXrFrames_
                << ",req:" << intervalRequests_
                << ",fresh:" << intervalFresh_
                << ",cached:" << intervalCached_
                << ",other:" << intervalOtherLayer_
                << ",noLayer:" << intervalNoLayer_
                << ",tagged:" << intervalTaggedCandidates_
                << ",latestMatch:" << intervalLatestRequestMatches_
                << ",latestReq:" << requestId_
                << ",candidateReq:" << lastCandidateRequestId_
                << ",clientAccepted:"
                << (haveClient ? client.acceptedRequestId : 0u)
                << ",clientPresented:"
                << (haveClient ? client.presentedRequestId : 0u)
                << ",clientTimeouts:"
                << (haveClient ? client.timeoutCount : 0u)
                << ",clientWaitUs:"
                << (haveClient ? client.lastWaitUs : 0u)
                << ",serialMatch:" << intervalSerializedMatches_
                << ",serialTimeout:" << intervalSerialTimeouts_
                << ",serialWaitAvgMax:";
            const double avg = intervalSerialWaitCount_
                ? intervalSerialWaitMs_ /
                    static_cast<double>(intervalSerialWaitCount_)
                : 0.0;
            out << avg << "/" << intervalSerialWaitMaxMs_ << "}";

            intervalXrFrames_ = 0;
            intervalRequests_ = 0;
            intervalFresh_ = 0;
            intervalCached_ = 0;
            intervalOtherLayer_ = 0;
            intervalNoLayer_ = 0;
            intervalTaggedCandidates_ = 0;
            intervalLatestRequestMatches_ = 0;
            intervalSerializedMatches_ = 0;
            intervalSerialTimeouts_ = 0;
            intervalSerialWaitCount_ = 0;
            intervalSerialWaitMs_ = 0.0;
            intervalSerialWaitMaxMs_ = 0.0;
        }

    private:
        void ObserveRuntimeRefresh(XrDuration predictedDisplayPeriod) noexcept
        {
            if (predictedDisplayPeriod <= 0)
                return;
            const double periodMs =
                static_cast<double>(predictedDisplayPeriod) / 1000000.0;
            const double hz =
                1000000000.0 / static_cast<double>(predictedDisplayPeriod);
            if (!std::isfinite(periodMs) || !std::isfinite(hz) ||
                hz < 30.0 || hz > 180.0)
                return;

            sessionEpoch_.actualDisplayPeriodMs = periodMs;
            // Small EWMA filters occasional runtime period noise without hiding
            // a real 72/80/90/120 Hz mode switch.
            sessionEpoch_.actualXrHz = sessionEpoch_.actualXrHz > 0.0
                ? sessionEpoch_.actualXrHz * 0.90 + hz * 0.10
                : hz;

            if (OutRunVrFileLoggingEnabled() &&
                (sessionEpoch_.lastLoggedXrHz <= 0.0 ||
                 std::fabs(sessionEpoch_.actualXrHz - sessionEpoch_.lastLoggedXrHz) >= 0.75))
            {
                sessionEpoch_.lastLoggedXrHz = sessionEpoch_.actualXrHz;
                const double ratio = sessionEpoch_.activeRenderHz > 0.0f
                    ? sessionEpoch_.actualXrHz / static_cast<double>(sessionEpoch_.activeRenderHz) : 0.0;
                const double nearestInteger = std::round(ratio);
                const bool integerCadence = ratio >= 1.0 &&
                    nearestInteger >= 1.0 &&
                    std::fabs(ratio - nearestInteger) <= 0.02;
                std::cout
                    << "[R35 refresh] actualXrHz=" << sessionEpoch_.actualXrHz
                    << " displayPeriodMs=" << sessionEpoch_.actualDisplayPeriodMs
                    << " requestedOverrideHz=" << requestedRefreshHz_
                    << " configuredTargetHz=" << configuredTargetHz_
                    << " maxRenderHz=" << maxRenderHz_
                    << " activeRenderHz=" << sessionEpoch_.activeRenderHz
                    << " ratio=" << ratio
                    << " ratioKind="
                    << (integerCadence ? "integer" : "fractional")
                    << "\n";
            }
        }

        void Publish() noexcept
        {
            if (!host_)
                return;
            LONG seq = InterlockedIncrement(
                reinterpret_cast<volatile LONG*>(&host_->sequence));
            if ((seq & 1) == 0)
                InterlockedIncrement(
                    reinterpret_cast<volatile LONG*>(&host_->sequence));
            MemoryBarrier();
            host_->magic = OutRunVR::CadenceV1::HostMagic;
            host_->version = OutRunVR::CadenceV1::ProtocolVersion;
            host_->structSize = sizeof(*host_);
            host_->hostPid = GetCurrentProcessId();
            host_->flags =
                (enabled_ ? OutRunVR::CadenceV1::HostEnabled : 0u) |
                (running_ ? OutRunVR::CadenceV1::HostRunning : 0u) |
                (mode_ >= 2
                    ? OutRunVR::CadenceV1::HostSerializedProbe : 0u);
            host_->requestId = requestId_;
            host_->poseSequence = poseSequence_;
            host_->targetHzMilli = static_cast<std::uint32_t>(
                std::lround(std::max(0.0f, sessionEpoch_.activeRenderHz) * 1000.0f));
            host_->timeoutMs = timeoutMs_;
            host_->requestQpc = requestQpc_;
            host_->predictedDisplayTime = predictedDisplayTime_;
            host_->predictedDisplayPeriod = predictedDisplayPeriod_;
            MemoryBarrier();
            seq = InterlockedIncrement(
                reinterpret_cast<volatile LONG*>(&host_->sequence));
            if (seq & 1)
                InterlockedIncrement(
                    reinterpret_cast<volatile LONG*>(&host_->sequence));
        }

        bool EnsureClient() noexcept
        {
            if (client_)
                return true;
            clientMapping_ = OpenFileMappingW(
                FILE_MAP_READ, FALSE, OutRunVR::CadenceV1::ClientStateName);
            if (!clientMapping_)
                return false;
            client_ = static_cast<const OutRunVR::CadenceV1::ClientState*>(
                MapViewOfFile(clientMapping_, FILE_MAP_READ, 0, 0,
                    sizeof(OutRunVR::CadenceV1::ClientState)));
            if (!client_)
            {
                CloseHandle(clientMapping_);
                clientMapping_ = nullptr;
                return false;
            }
            return true;
        }

        bool ReadClient(OutRunVR::CadenceV1::ClientState& out) noexcept
        {
            if (!EnsureClient())
                return false;
            for (int attempt = 0; attempt < 4; ++attempt)
            {
                const std::uint32_t before = client_->sequence;
                if (before & 1u)
                    continue;
                MemoryBarrier();
                std::memcpy(&out, client_, sizeof(out));
                MemoryBarrier();
                const std::uint32_t after = client_->sequence;
                if (before == after && !(after & 1u) &&
                    out.magic == OutRunVR::CadenceV1::ClientMagic &&
                    out.version == OutRunVR::CadenceV1::ProtocolVersion &&
                    out.structSize == sizeof(out))
                    return true;
            }
            return false;
        }

        int mode_ = 0;
        float configuredTargetHz_ = 0.0f;
        float maxRenderHz_ = 120.0f;
        std::uint32_t timeoutMs_ = 35;
        float requestedRefreshHz_ = 0.0f;
        bool enabled_ = false;
        bool running_ = false;
        OutRunVR::CadenceSchedule::SessionEpoch sessionEpoch_{};
        HANDLE hostMapping_ = nullptr;
        OutRunVR::CadenceV1::HostState* host_ = nullptr;
        HANDLE clientMapping_ = nullptr;
        const OutRunVR::CadenceV1::ClientState* client_ = nullptr;
        HANDLE requestEvent_ = nullptr;
        HANDLE presentedEvent_ = nullptr;
        std::uint32_t requestId_ = 0;
        std::uint32_t poseSequence_ = 0;
        std::int64_t requestQpc_ = 0;
        XrTime predictedDisplayTime_ = 0;
        XrDuration predictedDisplayPeriod_ = 0;

        std::uint64_t intervalXrFrames_ = 0;
        std::uint64_t intervalRequests_ = 0;
        std::uint64_t intervalFresh_ = 0;
        std::uint64_t intervalCached_ = 0;
        std::uint64_t intervalOtherLayer_ = 0;
        std::uint64_t intervalNoLayer_ = 0;
        std::uint64_t intervalTaggedCandidates_ = 0;
        std::uint64_t intervalLatestRequestMatches_ = 0;
        std::uint64_t intervalSerializedMatches_ = 0;
        std::uint64_t intervalSerialTimeouts_ = 0;
        std::uint64_t intervalSerialWaitCount_ = 0;
        double intervalSerialWaitMs_ = 0.0;
        double intervalSerialWaitMaxMs_ = 0.0;
        std::uint32_t lastCandidateRequestId_ = 0;
    };

}

int main(int argc, char** argv)
{
    XrInstance instance = XR_NULL_HANDLE;
    XrSession session = XR_NULL_HANDLE;
    XrSpace localSpace = XR_NULL_HANDLE;
    XrSpace viewSpace = XR_NULL_HANDLE;
    D3DObjects d3d; // graphics binding outlives both the try scope and XR teardown

    try
    {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        ParseRuntimeOverride(argc, argv);
        const float renderScale = ReadRenderScale(argc, argv);
        const bool directTransportEnabled = DirectTransportEnabled();
        const bool directTransportOnly =
            directTransportEnabled && DirectTransportOnly();
        const bool disableDesktopDuplication = DisableDesktopDuplication();
        const float targetRefreshRateHz = RequestedRefreshRateHz();
        const int cadenceMode = std::clamp(
            R35ReadEnvInt("OUTRUN_VR_CADENCE_MODE", 1), 0, 2);
        const float cadenceTargetHz = std::clamp(
            R35ReadEnvFloat("OUTRUN_VR_CADENCE_TARGET_HZ", 0.0f),
            0.0f, 120.0f);
        const float cadenceMaxHz = std::clamp(
            R35ReadEnvFloat("OUTRUN_VR_CADENCE_MAX_HZ", 120.0f),
            60.0f, 120.0f);
        const std::uint32_t cadenceTimeoutMs =
            static_cast<std::uint32_t>(std::clamp(
                R35ReadEnvFloat("OUTRUN_VR_CADENCE_TIMEOUT_MS", 35.0f),
                5.0f, 100.0f));
        // Window acquisition is deferred until the XR per-eye extent has been
        // published. Waiting here would deadlock game config and host startup.

        if (!HasExtension(XR_KHR_D3D11_ENABLE_EXTENSION_NAME))
            throw std::runtime_error("runtime lacks XR_KHR_D3D11_enable");

        std::vector<const char*> extensions{
            XR_KHR_D3D11_ENABLE_EXTENSION_NAME
        };
        bool displayRefreshExtensionEnabled = false;
#ifdef XR_FB_display_refresh_rate
        if (targetRefreshRateHz > 0.0f &&
            HasExtension(XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME))
        {
            extensions.push_back(
                XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME);
            displayRefreshExtensionEnabled = true;
        }
#endif

        XrInstanceCreateInfo ii{ XR_TYPE_INSTANCE_CREATE_INFO };
        strncpy_s(ii.applicationInfo.applicationName, sizeof(ii.applicationInfo.applicationName),
            "OutRun 2006 True Stereo VR", _TRUNCATE);
        ii.applicationInfo.applicationVersion = 1;
        strncpy_s(ii.applicationInfo.engineName, sizeof(ii.applicationInfo.engineName),
            "OutRun2006Tweaks", _TRUNCATE);
        ii.applicationInfo.engineVersion = 1;
        ii.applicationInfo.apiVersion = XR_CURRENT_API_VERSION;
        ii.enabledExtensionCount =
            static_cast<std::uint32_t>(extensions.size());
        ii.enabledExtensionNames = extensions.data();
        CheckXr(xrCreateInstance(&ii, &instance), "xrCreateInstance");

        XrInstanceProperties ip{ XR_TYPE_INSTANCE_PROPERTIES };
        CheckXr(xrGetInstanceProperties(instance, &ip), "xrGetInstanceProperties");
        std::cout << "OpenXR runtime: " << ip.runtimeName << " "
                  << XR_VERSION_MAJOR(ip.runtimeVersion) << "."
                  << XR_VERSION_MINOR(ip.runtimeVersion) << "."
                  << XR_VERSION_PATCH(ip.runtimeVersion) << "\n";

        XrSystemGetInfo sgi{ XR_TYPE_SYSTEM_GET_INFO };
        sgi.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
        XrSystemId system = XR_NULL_SYSTEM_ID;
        for (;;)
        {
            const XrResult r = xrGetSystem(instance, &sgi, &system);
            if (r == XR_ERROR_FORM_FACTOR_UNAVAILABLE) { Sleep(1000); continue; }
            CheckXr(r, "xrGetSystem"); break;
        }

        PFN_xrGetD3D11GraphicsRequirementsKHR getReq = nullptr;
        CheckXr(xrGetInstanceProcAddr(instance, "xrGetD3D11GraphicsRequirementsKHR",
            reinterpret_cast<PFN_xrVoidFunction*>(&getReq)), "xrGetInstanceProcAddr");
        XrGraphicsRequirementsD3D11KHR req{ XR_TYPE_GRAPHICS_REQUIREMENTS_D3D11_KHR };
        CheckXr(getReq(instance, system, &req), "xrGetD3D11GraphicsRequirementsKHR");
        d3d = CreateD3D11Device(req);

        XrGraphicsBindingD3D11KHR binding{ XR_TYPE_GRAPHICS_BINDING_D3D11_KHR };
        binding.device = d3d.device;
        XrSessionCreateInfo si{ XR_TYPE_SESSION_CREATE_INFO };
        si.next = &binding; si.systemId = system;
        CheckXr(xrCreateSession(instance, &si, &session), "xrCreateSession");

        std::cout
            << "VR transport: directEnabled="
            << (directTransportEnabled ? 1 : 0)
            << " directOnly=" << (directTransportOnly ? 1 : 0)
            << " refreshOverrideHz=" << targetRefreshRateHz
            << " refreshPolicy="
            << (targetRefreshRateHz > 0.0f ? "explicit-request" : "runtime-owned")
            << " cadenceMode=" << cadenceMode
            << " cadenceTargetHz=" << cadenceTargetHz
            << " cadenceMaxHz=" << cadenceMaxHz
            << " cadenceTimeoutMs=" << cadenceTimeoutMs
            << "\n";
#ifdef XR_FB_display_refresh_rate
        if (displayRefreshExtensionEnabled)
            TryRequestDisplayRefreshRate(
                instance, session, targetRefreshRateHz);
        else if (targetRefreshRateHz > 0.0f)
            std::cout
                << "XR_FB_display_refresh_rate unavailable; runtime refresh rate unchanged.\n";
#else
        if (targetRefreshRateHz > 0.0f)
            std::cout
                << "OpenXR headers do not expose XR_FB_display_refresh_rate; runtime refresh rate unchanged.\n";
#endif

        XrPosef identity{}; identity.orientation.w = 1;
        XrReferenceSpaceCreateInfo li{ XR_TYPE_REFERENCE_SPACE_CREATE_INFO };
        li.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL; li.poseInReferenceSpace = identity;
        CheckXr(xrCreateReferenceSpace(session, &li, &localSpace), "xrCreateReferenceSpace LOCAL");
        XrReferenceSpaceCreateInfo vi{ XR_TYPE_REFERENCE_SPACE_CREATE_INFO };
        vi.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW; vi.poseInReferenceSpace = identity;
        CheckXr(xrCreateReferenceSpace(session, &vi, &viewSpace), "xrCreateReferenceSpace VIEW");

        std::uint32_t cc = 0;
        CheckXr(xrEnumerateViewConfigurationViews(instance, system,
            XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &cc, nullptr),
            "xrEnumerateViewConfigurationViews count");
        if (cc < 2) throw std::runtime_error("runtime has fewer than two stereo views");
        std::vector<XrViewConfigurationView> cv(cc);
        for (auto& c : cv) c = { XR_TYPE_VIEW_CONFIGURATION_VIEW };
        CheckXr(xrEnumerateViewConfigurationViews(instance, system,
            XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, cc, &cc, cv.data()),
            "xrEnumerateViewConfigurationViews list");
        std::array<XrViewConfigurationView, 2> configs{ cv[0], cv[1] };

        // Use the same per-eye allocation policy as StereoCompositor's
        // CreateProjectionSwapchain. This publishes the exact expected extent
        // before the game creates its D3D9 window; a later mismatch fails closed.
        const auto startupEyeExtent = OutRunVR::EyeExtent::ResolveHost(
            { {configs[0].recommendedImageRectWidth,
               configs[0].recommendedImageRectHeight},
              {configs[0].maxImageRectWidth,
               configs[0].maxImageRectHeight} },
            { {configs[1].recommendedImageRectWidth,
               configs[1].recommendedImageRectHeight},
              {configs[1].maxImageRectWidth,
               configs[1].maxImageRectHeight} },
            renderScale);
        if (!OutRunVR::EyeExtent::Valid(
                OutRunVR::EyeExtent::ResolveStartup(
                    startupEyeExtent, startupEyeExtent)))
            throw std::runtime_error("XR startup eye extent invalid for D3D9Ex");

        SharedWriter shared(req.adapterLuid);
        shared.PublishStartupEyeExtent(startupEyeExtent);
        std::cout << "XR startup: published VDXR allocated eye "
                  << startupEyeExtent.width << 'x' << startupEyeExtent.height
                  << " before D3D9 window creation.\\n";
        HWND gameWindow = WaitForGameWindow();
        DWORD gamePid = 0;
        GetWindowThreadProcessId(gameWindow, &gamePid);

        R35CadenceHost cadence(cadenceMode, cadenceTargetHz,
            cadenceMaxHz, cadenceTimeoutMs, targetRefreshRateHz);
        RenderFrameReader renderFrames;
        StereoCompositor compositor(session, d3d.device, d3d.context, gameWindow,
            configs, directTransportEnabled, directTransportOnly,
            disableDesktopDuplication, renderScale);
        compositor.Initialize();
        const auto allocatedEyeExtent = compositor.AllocatedEyeExtent();
        if (!OutRunVR::EyeExtent::Equal(
                allocatedEyeExtent, startupEyeExtent))
            throw std::runtime_error(
                "XR swapchain allocation changed since startup prepublication");
        shared.SetAllocatedEyeExtent(allocatedEyeExtent);
        ViewHistory viewHistory;
        HostTimings timings;
        std::ofstream pipelineLog;
        if (OutRunVrFileLoggingEnabled())
            pipelineLog.open("outrun-vr-host-pipeline.log",
                std::ios::out | std::ios::trunc);
        LARGE_INTEGER qpcFrequency{};
        QueryPerformanceFrequency(&qpcFrequency);
        // Opt-in only: no frame-selection, render ownership, or GPU ACK changes.
        OutRunVR::Pacing::Buffer pacingBuffer;
        std::ofstream pacingLog;
        if (OutRunVR::Pacing::Enabled() && OutRunVrFileLoggingEnabled())
        {
            pacingLog.open("outrun-vr-frame-pacing.csv",
                std::ios::out | std::ios::trunc);
            if (pacingLog)
                pacingLog << "xrTick,gameRunGeneration,gameFrameId,cached,"
                          << "gameRenderCpuMs,gamePresentCpuMs,gamePresentToHostMs,"
                          << "hostCaptureCpuMs,hostCopyCpuMs,hostRenderCpuMs,"
                          << "xrWaitFrameMs,xrEndFrameMs\n";
        }
        std::uint64_t pacingXrTick = 0;
        ULONGLONG lastPipelineTelemetryMs = 0;
        R23PipelineWindow pipelineWindow;
        const XrEnvironmentBlendMode blend = ChooseBlendMode(instance, system);

        bool running = false, quit = false, exitRequested = false;
        bool instanceLost = false;
        ULONGLONG exitRequestMs = 0;
        XrSessionState state = XR_SESSION_STATE_UNKNOWN;
        LARGE_INTEGER lastXrWaitReturnQpc{};
        OutRunVR::ClientPresentationMode lastPresentation = OutRunVR::PresentationUnknown;
        std::array<XrView, 2> matchedViews{};
        bool matchedStereoValid = false;
        std::uint32_t matchedStereoFrameId = 0;
        std::uint32_t matchedStereoPoseSequence = 0;
        std::uint32_t lastProcessedStereoFrame = 0;
        OutRunVrDirectRunEpoch::Cursor directRunEpoch{};
        R41DirectRetirement directRetirement{};
        ULONGLONG lastStereoMatchMs = 0;
        std::array<XrCompositionLayerProjectionView, 2>
            cachedProjectionViews{};
        bool cachedProjectionValid = false;
        std::uint64_t cachedProjectionRelease = 0;
        std::uint32_t cachedProjectionFrameId = 0;
        std::uint32_t cachedProjectionPoseSequence = 0;
        ULONGLONG cachedProjectionRenderedMs = 0;
        OutRunVrStartupQuad::Bridge bootstrapQuad{};
        bool cachedMenuProjectionValid = false;
        std::uint32_t cachedMenuGameState = 0xFFFFFFFFu;
        float cachedMenuScale = -1.0f;
        bool cachedMenuLetterbox = false;
        std::uint64_t cachedMenuCaptureGeneration = 0;
        std::array<XrFovf, 2> cachedMenuSourceFov{};
        bool cachedMenuSourceFovValid = false;
        bool awaitingFirstGameplayStereo = false;
        OutRunVrTheaterCenter::Latch theaterCenter;
        bool theaterWaiting = false;
        XrPosef menuProjectionAnchor{};
        menuProjectionAnchor.orientation.w = 1.0f;
        bool menuProjectionAnchorValid = false;
        bool refreshMenuAnchorAfterLocate = true;
        bool unseenTheaterProposal = false;
        // A zero-time F10/focus event must not replace a runtime change
        // announced for a later display time, or vice versa.
        using TimedOrigin = OutRunVrR26RecenterHardening::TimedOrigin;
        std::vector<TimedOrigin> pendingReferenceSpaceChanges;
        bool needTrackedRaceOrigin = false;
        R23FieldHostLog fieldHost;
        std::uint64_t fieldTransition = 0;

        while (!quit)
        {
            // A global legacy bridge can outlive a fast game restart. If a new
            // live x86 client takes ownership while this host is still bound to
            // an older game window, shut down cleanly so the game's auto-launch
            // helper can start a host attached to the new PID.
            const DWORD publishedClientPid = SharedClientPid();
            if (!exitRequested && publishedClientPid &&
                publishedClientPid != gamePid &&
                QueryProcessLiveness(publishedClientPid) == ProcessLiveness::Alive &&
                FindGameWindow(publishedClientPid))
            {
                exitRequested = true;
                exitRequestMs = GetTickCount64();
                OutRunVrR23VerifiedBundle::Invalidate();
                if (session != XR_NULL_HANDLE)
                    xrRequestExitSession(session);
                std::cout << "VR client changed from pid=" << gamePid
                          << " to pid=" << publishedClientPid
                          << "; restarting host binding.\n";
            }

            if (!compositor.GameAlive() && !exitRequested)
            {
                exitRequested = true; exitRequestMs = GetTickCount64();
                OutRunVrR23VerifiedBundle::Invalidate();
                if (session != XR_NULL_HANDLE) xrRequestExitSession(session);
                std::cout << "OutRun exited; requesting OpenXR shutdown.\n";
            }

            while (!quit)
            {
                XrEventDataBuffer event{ XR_TYPE_EVENT_DATA_BUFFER };
                const XrResult poll = xrPollEvent(instance, &event);
                if (poll == XR_EVENT_UNAVAILABLE)
                    break;
                if (poll == XR_ERROR_INSTANCE_LOST || (poll == XR_SUCCESS &&
                    event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING))
                {
                    // Leave through normal ordered shutdown. Do not start a
                    // competing host; a supervised launcher owns any retry.
                    instanceLost = true;
                    quit = true;
                    cadence.SetRunning(false);
                    std::cerr << "OpenXR instance "
                              << (poll == XR_ERROR_INSTANCE_LOST ? "lost" : "loss pending")
                              << "; shutting down VR host. Restart VR after runtime recovery.\n";
                    break;
                }
                CheckXr(poll, "xrPollEvent");
                if (poll != XR_SUCCESS) break; // no event payload on other statuses
                if (event.type == XR_TYPE_EVENT_DATA_EVENTS_LOST)
                    bootstrapQuad.Reset();
                if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED)
                {
                    // A focus loss and regain may arrive in a single pump.
                    bootstrapQuad.Reset();
                    auto* e = reinterpret_cast<XrEventDataSessionStateChanged*>(&event);
                    state = e->state;
                    if (fieldHost)
                    {
                        ++fieldTransition;
                        fieldHost.Row("session_state", static_cast<int>(state), e->time, e->session == session, running);
                    }
                    if (state == XR_SESSION_STATE_READY && !running)
                    {
                        XrSessionBeginInfo begin{ XR_TYPE_SESSION_BEGIN_INFO };
                        begin.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                        CheckXr(xrBeginSession(session, &begin), "xrBeginSession");
                        running = true;
                        cadence.SetRunning(true);
                    }
                    else if (state == XR_SESSION_STATE_STOPPING && running)
                    {
                        CheckXr(xrEndSession(session), "xrEndSession");
                        running = false; cadence.SetRunning(false); viewHistory.Clear(); matchedStereoValid = false;
                        lastStereoMatchMs = 0; cachedProjectionValid = false;
                        cachedProjectionRenderedMs = 0;
                        cachedMenuProjectionValid = false;
                        awaitingFirstGameplayStereo = false;
                        menuProjectionAnchorValid = false;
                        refreshMenuAnchorAfterLocate = true;
                        compositor.ReferenceSpaceChanged();
                        theaterCenter.Enter(false);
                        R23RetireSessionDirectGpu(compositor);
                        OutRunVrR23VerifiedBundle::Invalidate();
                        if (directTransportOnly)
                            directRetirement.Discard(renderFrames, directRunEpoch, lastProcessedStereoFrame);
                        else
                        {
                            OutRunVR::SharedRenderFrameState rf{};
                            if (renderFrames.Read(rf)) lastProcessedStereoFrame = rf.frameId;
                        }
                    }
                    else if (state == XR_SESSION_STATE_EXITING || state == XR_SESSION_STATE_LOSS_PENDING)
                        quit = true;
                }
                else if (event.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING)
                {
                    const auto* e = reinterpret_cast<XrEventDataReferenceSpaceChangePending*>(&event);
                    // poseInPreviousSpace is undefined when poseValid is false.
                    const auto transform = e->poseValid ? e->poseInPreviousSpace : XrPosef{};
                    if (fieldHost)
                    {
                        ++fieldTransition;
                        fieldHost.Row("space_event", static_cast<int>(e->referenceSpaceType), e->changeTime,
                            e->session == session, e->poseValid,
                            transform.position.x, transform.position.y, transform.position.z,
                            transform.orientation.x, transform.orientation.y, transform.orientation.z, transform.orientation.w);
                    }
                    if (e->session == session ||
                        (e->session == XR_NULL_HANDLE && e->changeTime == 0 &&
                         e->referenceSpaceType == XR_REFERENCE_SPACE_TYPE_LOCAL))
                    {
                        // Immediate synthetic signals have no natural-space
                        // transform. Never reinterpret STAGE as LOCAL.
                        const bool natural = e->changeTime != 0 &&
                            e->referenceSpaceType == XR_REFERENCE_SPACE_TYPE_LOCAL;
                        const TimedOrigin change{e->changeTime, natural, e->poseValid != 0, transform};
                        const auto pos = std::upper_bound(pendingReferenceSpaceChanges.begin(),
                            pendingReferenceSpaceChanges.end(), change.when,
                            [](XrTime t, const TimedOrigin& x){return t < x.when;});
                        pendingReferenceSpaceChanges.insert(pos,change);
                    }
                }
            }

            if (quit) break;
            if (exitRequested && GetTickCount64() - exitRequestMs > 2000) break;
            if (directTransportOnly)
                directRetirement.Service(renderFrames, directRunEpoch, lastProcessedStereoFrame);
            if (!running) { Sleep(10); continue; }

            XrFrameWaitInfo wi{ XR_TYPE_FRAME_WAIT_INFO };
            XrFrameState fs{ XR_TYPE_FRAME_STATE };
            LARGE_INTEGER ws{}, we{}; QueryPerformanceCounter(&ws);
            const auto waitResult = CheckXr(xrWaitFrame(session, &wi, &fs), "xrWaitFrame");
            QueryPerformanceCounter(&we);
            const double xrWaitFrameMs = timings.Ms(ws, we);
            timings.wait.Add(xrWaitFrameMs);
            const double xrFrameIntervalMs =
                lastXrWaitReturnQpc.QuadPart > 0 && qpcFrequency.QuadPart > 0 &&
                we.QuadPart >= lastXrWaitReturnQpc.QuadPart
                ? static_cast<double>(we.QuadPart - lastXrWaitReturnQpc.QuadPart) *
                    1000.0 / static_cast<double>(qpcFrequency.QuadPart)
                : 0.0;
            lastXrWaitReturnQpc = we;

            bool spatialCachesInvalidatedThisFrame = false;
            const bool race = shared.Presentation() == OutRunVR::PresentationGameplay;
            bool keepGameBasis = race;
            if (race) OutRunVrR26RecenterHardening::ConsumeGameplayFocus();
            else needTrackedRaceOrigin = false;
            const auto invalidateSpatialCaches = [&]()
            {
                // Cache invalidation is not itself a change to gameplay forward.
                if (!keepGameBasis) shared.ReferenceSpaceChanged();
                compositor.ReferenceSpaceChanged(); viewHistory.Clear();
                OutRunVrR26RecenterHardening::InvalidateFallbackAnchor();
                matchedStereoValid = false; cachedProjectionValid = false;
                cachedProjectionRenderedMs = 0;
                cachedMenuProjectionValid = false;
                cachedMenuSourceFovValid = false;
                awaitingFirstGameplayStereo = false;
                menuProjectionAnchorValid = false;
                refreshMenuAnchorAfterLocate = true;
                OutRunVrR23VerifiedBundle::Invalidate();
                if (directTransportOnly)
                    directRetirement.Discard(renderFrames, directRunEpoch, lastProcessedStereoFrame);
                else
                {
                    OutRunVR::SharedRenderFrameState rf{};
                    lastProcessedStereoFrame = renderFrames.Read(rf) ? rf.frameId : shared.ReadStereoMeta().frame;
                }
                spatialCachesInvalidatedThisFrame = true;
                if (fieldHost)
                {
                    ++fieldTransition;
                    fieldHost.Row("cache_invalidated", fs.predictedDisplayTime,
                        OutRunVrR26RecenterHardening::ApplicationSpaceGeneration.load(std::memory_order_acquire),
                        lastProcessedStereoFrame);
                }
            };
            // Coalesce changes effective by this frame only. A startup quad
            // rebuilt between poll and changeTime still belongs to the old LOCAL.
            auto due = pendingReferenceSpaceChanges.begin();
            bool moved = false;
            XrPosef nextOffset = OutRunVrR26RecenterHardening::NaturalFromApplication;
            for (; due != pendingReferenceSpaceChanges.end(); ++due)
            {
                const XrTime when = due->when;
                if (!(when == 0 || fs.predictedDisplayTime >= when)) break;
                if (keepGameBasis && due->runtimeLocal)
                {
                    moved = true;
                    keepGameBasis = due->valid && OutRunVrR26RecenterHardening::RebaseOffset(
                        nextOffset, due->previousFromNext);
                }
            }
            if (due != pendingReferenceSpaceChanges.begin())
            {
                if (moved && keepGameBasis)
                    keepGameBasis = OutRunVrR26RecenterHardening::RebindGameplayLocal(
                        session, localSpace, nextOffset);
                // An unknown transform cannot carry forward the previous
                // origin. Only let a fresh tracked, focused pose seed it.
                if (race && !keepGameBasis) needTrackedRaceOrigin = true;
                if (fieldHost) fieldHost.Row("race_basis", fs.predictedDisplayTime,
                    race, moved, keepGameBasis, needTrackedRaceOrigin);
                invalidateSpatialCaches();
                pendingReferenceSpaceChanges.erase(pendingReferenceSpaceChanges.begin(), due);
            }

            XrFrameBeginInfo bi{ XR_TYPE_FRAME_BEGIN_INFO };
            const auto beginResult = xrBeginFrame(session, &bi);
            CheckXr(beginResult, "xrBeginFrame");
            // A failed automatic/explicit recenter stays pending. The one-shot
            // synthetic event may have already been consumed and a theater
            // anchor rebuilt in the OLD LOCAL. Invalidate at actual generation
            // commit as well; do not submit an old-coordinate quad in new LOCAL.
            // For the immediate-success case the event already did the work.
            const auto beforeRecenter = OutRunVrR26RecenterHardening::ApplicationSpaceGeneration.load(
                std::memory_order_acquire);
            OutRunVrRecenterGeneration::ApplyAndInvalidate(
                spatialCachesInvalidatedThisFrame,
                [] {
                    return OutRunVrR26RecenterHardening::ApplicationSpaceGeneration.load(
                        std::memory_order_acquire);
                },
                [&] {
                    return OutRunVrR26RecenterHardening::ApplyPendingApplicationRecenter(
                        session, viewSpace, localSpace, fs.predictedDisplayTime,
                        state == XR_SESSION_STATE_FOCUSED && fs.shouldRender == XR_TRUE);
                },
                invalidateSpatialCaches);
            if (keepGameBasis && beforeRecenter !=
                OutRunVrR26RecenterHardening::ApplicationSpaceGeneration.load(std::memory_order_acquire))
            {
                // An explicit, successfully committed F10 overrides continuity.
                shared.ReferenceSpaceChanged();
                needTrackedRaceOrigin = false;
            }
            XrSpaceLocation head{ XR_TYPE_SPACE_LOCATION };
            const auto headResult = CheckXr(xrLocateSpace(viewSpace, localSpace, fs.predictedDisplayTime, &head), "xrLocateSpace");
            std::array<XrView, 2> views{}; for (auto& v : views) v = { XR_TYPE_VIEW };
            XrViewState vs{ XR_TYPE_VIEW_STATE };
            XrViewLocateInfo vl{ XR_TYPE_VIEW_LOCATE_INFO };
            vl.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
            vl.displayTime = fs.predictedDisplayTime; vl.space = localSpace;
            std::uint32_t vc = 0;
            const auto viewsResult = CheckXr(xrLocateViews(session, &vl, &vs, 2, &vc, views.data()), "xrLocateViews");

            constexpr XrSpaceLocationFlags R45MenuAnchorFlags =
                XR_SPACE_LOCATION_ORIENTATION_VALID_BIT |
                XR_SPACE_LOCATION_POSITION_VALID_BIT;
            if (needTrackedRaceOrigin && state == XR_SESSION_STATE_FOCUSED &&
                fs.shouldRender == XR_TRUE && vc == 2 &&
                (head.locationFlags & R45MenuAnchorFlags) == R45MenuAnchorFlags &&
                (head.locationFlags & XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT) &&
                (head.locationFlags & XR_SPACE_LOCATION_POSITION_TRACKED_BIT) &&
                (vs.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT) &&
                (vs.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT))
                needTrackedRaceOrigin = false;
            const std::uint32_t hostSequence = shared.Write(head, views, vc, configs,
                state, vs.viewStateFlags, fs.shouldRender == XR_TRUE && !needTrackedRaceOrigin,
                directTransportEnabled,
                compositor.DirectTransportReady(), ip.runtimeName);
            if (directTransportEnabled) shared.ServiceInteropProbe(d3d.device, d3d.context);
            const XrViewStateFlags neededViews = XR_VIEW_STATE_ORIENTATION_VALID_BIT |
                XR_VIEW_STATE_POSITION_VALID_BIT;
            if (vc >= 2 && (vs.viewStateFlags & neededViews) == neededViews)
                viewHistory.Store(hostSequence, views);

            // R35: xrBeginFrame has already succeeded and the due pose has
            // been published. Only now release the next game frame.
            const auto cadenceRequest =
                cadence.IssueIfDue(fs, hostSequence);
            const double cadenceSerialWaitMs =
                cadence.WaitForPresented(cadenceRequest, fs);

            XrFrameEndInfo end{ XR_TYPE_FRAME_END_INFO };
            end.displayTime = fs.predictedDisplayTime; end.environmentBlendMode = blend;
            const XrCompositionLayerBaseHeader* layers[1]{};
            std::array<XrCompositionLayerProjectionView, 2> pv{};
            XrCompositionLayerProjection projection{ XR_TYPE_COMPOSITION_LAYER_PROJECTION };
            XrCompositionLayerQuad quad{ XR_TYPE_COMPOSITION_LAYER_QUAD };

            const auto requestedPresentation = shared.Presentation();
            auto presentation = requestedPresentation;

            // T0/R46+P0: Gameplay can be announced before a releasable
            // stereo packet exists, and Frame.v2 may survive a fast game restart.
            // RenderFrameReader already rejects stale run identities; require the
            // same completed world/pose invariants used by production selection
            // before leaving the visible menu/loading projection.
            if (requestedPresentation == OutRunVR::PresentationGameplay &&
                lastPresentation != OutRunVR::PresentationGameplay)
            {
                OutRunVR::SharedRenderFrameState bootstrapFrame{};
                const bool haveBootstrapFrame =
                    renderFrames.Read(bootstrapFrame) &&
                    R23UsableGameplayBootstrapFrame(bootstrapFrame);
                if (!haveBootstrapFrame)
                    presentation = OutRunVR::PresentationTheater;
            }

            // R45: the game now publishes presentation from an explicit
            // GameState whitelist. Do not retain a stale stereo projection for
            // 750 ms after it says Theater; that hold was enough to transform
            // selector/result frames as gameplay and corrupt the preview car.

            if (presentation != lastPresentation)
            {
                compositor.ReferenceSpaceChanged(); matchedStereoValid = false;
                OutRunVrR23VerifiedBundle::Invalidate();
                if (directTransportOnly)
                {
                    // A valid first Gameplay packet is a candidate, not a
                    // receipt. R41 must select it (or a newer packet) and
                    // advance only on projection. Never cross an earlier
                    // STOPPING/origin watermark when re-entering Gameplay.
                    if (presentation != OutRunVR::PresentationGameplay &&
                        (lastPresentation == OutRunVR::PresentationGameplay ||
                         requestedPresentation != OutRunVR::PresentationGameplay))
                        directRetirement.Discard(renderFrames, directRunEpoch, lastProcessedStereoFrame);
                }
                else
                {
                    OutRunVR::SharedRenderFrameState rf{};
                    lastProcessedStereoFrame = renderFrames.Read(rf) ? rf.frameId : shared.ReadStereoMeta().frame;
                }
                if (presentation != OutRunVR::PresentationGameplay)
                {
                    cachedProjectionValid = false;
                    cachedProjectionRenderedMs = 0;
                    cachedMenuProjectionValid = false;
                    awaitingFirstGameplayStereo = false;
                    menuProjectionAnchorValid = false;
                    // A basis invalidation during the race can leave LOCAL's
                    // handle and generation unchanged. Do not carry that yaw.
                    if (refreshMenuAnchorAfterLocate) theaterCenter.accepted = false;
                    refreshMenuAnchorAfterLocate = true;
                    theaterCenter.Enter(lastPresentation == OutRunVR::PresentationGameplay);
                }
                else
                {
                    // R26's texture fallback does not own the independent
                    // released menu receipt. Never inherit a pre-race anchor.
                    OutRunVrR26RecenterHardening::InvalidateFallbackAnchor();
                    menuProjectionAnchorValid = false;
                    // Keep an eligible last visible menu quad only until
                    // the first actual stereo projection or the short deadline.
                    awaitingFirstGameplayStereo = true;
                }
                lastPresentation = presentation;
                std::cout << "VR presentation R45: "
                    << (presentation == OutRunVR::PresentationGameplay ? "true stereo projection" : "LOCAL-fixed mono 2D projection menu")
                    << ".\n";
            }

            // ReferenceSpaceChanged() on a presentation switch only clears
            // the compositor anchor. A real basis change invalidates this
            // independent receipt even if OpenXR reuses a handle value.
            bool menuQuadCandidate = false, bootstrapQuadHeld = false;
            OutRunVrStartupQuad::Tick quadTick{};
            const auto startupBasisPending = [&]()
            {
                using namespace OutRunVrR26RecenterHardening;
                return !pendingReferenceSpaceChanges.empty() || needTrackedRaceOrigin ||
                    PendingFocusRecenter || PendingApplicationRecenter.load(std::memory_order_acquire) ||
                    PendingGameRequestId.load(std::memory_order_acquire) != 0;
            };
            const auto startupQuadTick = [&](const OutRunVR::SharedRenderFrameState& owner)
            {
                using namespace OutRunVrR26RecenterHardening;
                constexpr auto headFlags = R45MenuAnchorFlags |
                    XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT | XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
                const auto eyeFlags = neededViews |
                    XR_VIEW_STATE_ORIENTATION_TRACKED_BIT | XR_VIEW_STATE_POSITION_TRACKED_BIT;
                const bool eligible = running && !exitRequested && directTransportOnly &&
                    state == XR_SESSION_STATE_FOCUSED && fs.shouldRender == XR_TRUE &&
                    waitResult == XR_SUCCESS && beginResult == XR_SUCCESS &&
                    headResult == XR_SUCCESS && viewsResult == XR_SUCCESS && vc == 2 &&
                    (head.locationFlags & headFlags) == headFlags &&
                    (vs.viewStateFlags & eyeFlags) == eyeFlags &&
                    !spatialCachesInvalidatedThisFrame && !startupBasisPending() &&
                    owner.clientPid == gamePid && publishedClientPid == gamePid &&
                    session == OutRunVrFinalTest::Session && localSpace == OutRunVrFinalTest::LocalSpace &&
                    compositor.device_ && compositor.device_ == OutRunVrFinalTest::Device &&
                    compositor.context_ == OutRunVrFinalTest::Context &&
                    compositor.device_->GetDeviceRemovedReason() == S_OK;
                return OutRunVrStartupQuad::Tick{
                    session, localSpace, compositor.theater_.handle, compositor.device_, compositor.context_,
                    ApplicationSpaceGeneration.load(std::memory_order_acquire),
                    compositor.captureOutputGeneration_, compositor.theater_.imageReceipt.serial,
                    owner.clientPid, owner.reserved[OutRunVR::RenderFrameRunGenerationIndex],
                    GetTickCount64(), fs.predictedDisplayTime, eligible};
            };
            bool layerReady = false;
            bool intentionalMonoProjection = false;
            bool theaterBlocked = presentation == OutRunVR::PresentationTheater &&
                fs.shouldRender == XR_TRUE;
            bool theaterSampled = false, theaterCandidate = false;
            std::uint32_t theaterState = 0xffffffffu;
            const char* finalLayerKind = "none";
            const char* candidateRejectReason = "not-evaluated";
            std::uint32_t candidateGameFrameId = 0;
            std::uint32_t candidatePoseSequence = 0;
            std::int64_t candidateGamePresentQpc = 0;
            std::uint32_t candidateCadenceRequestId = 0;
            double candidateConsumeAgeMs = -1.0;
            bool frameFreshProjection = false;
            bool frameCachedProjection = false;
            std::uint32_t skyNewDirectFrameId = 0;
            bool skyNewBundle = false;
            std::int64_t candidateCaptureQpc = 0;
            double candidateCaptureAgeMs = -1.0;
            double candidateCaptureMs = 0.0;
            double candidateCommitCopyMs = 0.0;
            double frameRenderMs = 0.0;
            if (fs.shouldRender == XR_TRUE && vc >= 2)
            {
                if (presentation == OutRunVR::PresentationGameplay)
                {
                    bool productionCaptureAttempted = false;
                    // Keep the classic result available if stereo validation
                    // fails and we recover with a mono layer this XR tick.
                    CaptureStatus capturedForTheater{};
                    bool newStereoCommitted = false;
                    bool pendingBundlePublish = false;
                    OutRunVR::SharedRenderFrameState pendingBundleFrame{};
                    OutRunVrR23VerifiedBundle::SourceKind pendingBundleSource =
                        OutRunVrR23VerifiedBundle::SourceKind::None;
                    std::int64_t pendingBundleCaptureQpc = 0;
                    OutRunVR::SharedRenderFrameState before{};
                    bool have = !directTransportOnly && renderFrames.Read(before);

                    // R41 DirectGPU latest-frame-wins. R37 walked the four
                    // producer slots oldest-first, which made VDXR display a
                    // permanent ~4-frame / 40-50 ms history behind the newest
                    // game Present. Select the newest complete frame in the
                    // current transport generation. Frames skipped without ever
                    // being sampled by D3D11 are immediately per-slot ACKed so
                    // the producer can recycle them; the selected frame keeps
                    // R32's GPU EVENT completion ACK.
                    if (directTransportOnly)
                    {
                        std::array<OutRunVR::SharedRenderFrameState,
                            OutRunVR::RenderFrameRingSize> history{};
                        std::size_t historyCount = 0;
                        OutRunVR::SharedRenderFrameState selectedDirect{};
                        bool foundDirect = false;
                        if (!directRetirement.discardPending &&
                            renderFrames.ReadHistory(history, historyCount))
                        {
                            // The Frame.v2 reader filters stale game-run
                            // identities. The host, however, may still hold a
                            // larger displayed frameId from a previous PID/
                            // runGeneration. Bind that cursor to this producer
                            // run before applying R37FrameIdBefore; otherwise
                            // the restarted game can never deliver fresh eyes.
                            // A same-run Reset/recenter does not clear cadence.
                            for (std::size_t i = 0; i < historyCount; ++i)
                            {
                                const auto& frame = history[i];
                                if (!frame.frameId ||
                                    frame.state != OutRunVR::StereoSbsActive ||
                                    (frame.flags & OutRunVR::RenderFrameDirectGpuTransport) == 0 ||
                                    (frame.flags & OutRunVR::RenderFramePresentInFlight) != 0 ||
                                    !frame.reserved[OutRunVR::RenderFrameRunGenerationIndex] ||
                                    !frame.clientPid)
                                    continue;
                                if (directRunEpoch.Observe({
                                        frame.reserved[OutRunVR::RenderFrameRunGenerationIndex],
                                        frame.clientPid }))
                                {
                                    bootstrapQuad.Reset();
                                    lastProcessedStereoFrame = 0;
                                    matchedStereoValid = false;
                                    cachedProjectionValid = false;
                                    cachedProjectionRenderedMs = 0;
                                    lastStereoMatchMs = 0;
                                    OutRunVrR23VerifiedBundle::Invalidate();
                                }
                                break;
                            }
                            // R41: one pass identifies the newest valid producer
                            // generation and its newest unconsumed frame. This
                            // eliminates a redundant ring scan each XR tick;
                            // newer but ineligible slots still fence off old runs.
                            const auto latest = OutRunVrDirectRingLatest::Pick(
                                history.data(), historyCount,
                                [](const auto& frame) noexcept {
                                    return frame.frameId &&
                                        frame.reserved[OutRunVR::RenderFrameDirectGenerationIndex] &&
                                        frame.state == OutRunVR::StereoSbsActive &&
                                        (frame.flags & OutRunVR::RenderFramePresentInFlight) == 0 &&
                                        (frame.flags & OutRunVR::RenderFrameDirectGpuTransport) != 0;
                                },
                                [&](const auto& frame) noexcept {
                                    const auto slot = frame.reserved[
                                        OutRunVR::RenderFrameDirectSlotIndex];
                                    return slot < OutRunVR::RenderFrameRingSize &&
                                        (lastProcessedStereoFrame == 0 ||
                                         R37FrameIdBefore(lastProcessedStereoFrame, frame.frameId));
                                },
                                [](const auto& frame) noexcept {
                                    return frame.reserved[
                                        OutRunVR::RenderFrameDirectGenerationIndex];
                                }, R37FrameIdBefore);
                            const std::uint32_t currentGeneration = latest.generation;
                            if (latest.index != OutRunVrDirectRingLatest::NoIndex)
                            {
                                selectedDirect = history[latest.index];
                                foundDirect = true;
                            }

                            if (foundDirect)
                            {
                                for (std::size_t i = 0; i < historyCount; ++i)
                                {
                                    const auto& frame = history[i];
                                    const std::uint32_t slot =
                                        frame.reserved[OutRunVR::RenderFrameDirectSlotIndex];
                                    const std::uint32_t generation =
                                        frame.reserved[OutRunVR::RenderFrameDirectGenerationIndex];
                                    // Never ACK a newer/in-flight frame, or a
                                    // recycled slot from another PID/run epoch.
                                    // Only older, unconsumed frames of the
                                    // selected producer run may be released.
                                    if (frame.state != OutRunVR::StereoSbsActive ||
                                        (frame.flags & OutRunVR::RenderFramePresentInFlight) != 0 ||
                                        (frame.flags & OutRunVR::RenderFrameDirectGpuTransport) == 0 ||
                                        slot >= OutRunVR::RenderFrameRingSize || slot != i ||
                                        !OutRunVrDirectRingSkipAck::CanAcknowledge(
                                            {frame.frameId, generation,
                                             frame.reserved[OutRunVR::RenderFrameRunGenerationIndex],
                                             frame.clientPid},
                                            {selectedDirect.frameId, currentGeneration,
                                             selectedDirect.reserved[OutRunVR::RenderFrameRunGenerationIndex],
                                             selectedDirect.clientPid},
                                            lastProcessedStereoFrame,
                                            R37FrameIdBefore))
                                        continue;

                                    // A failed projection or SafeEye timeout
                                    // can leave an older candidate GPU-owned.
                                    directRetirement.Release(frame);
                                }

                                before = selectedDirect;
                                have = true;
                                if (!R36FirstDirectBootstrapLogged)
                                {
                                    R36FirstDirectBootstrapLogged = true;
                                    std::cout
                                        << "[R41] DirectGPU latest-frame-wins active; selected frame="
                                        << before.frameId
                                        << " slot="
                                        << before.reserved[OutRunVR::RenderFrameDirectSlotIndex]
                                        << " generation="
                                        << before.reserved[OutRunVR::RenderFrameDirectGenerationIndex]
                                        << "; older unsampled ring frames are ACKed immediately.\n";
                                }
                            }
                            else
                            {
                                // R41: direct-only mode must never fall back to
                                // renderFrames.Read(before), because that snapshot
                                // can be an already displayed older ring entry.
                                have = false;
                            }
                        }
                        else
                        {
                            have = false;
                        }
                    }

                    constexpr std::uint32_t need = OutRunVR::RenderFrameStereoComplete |
                        OutRunVR::RenderFrameWorldStereo | OutRunVR::RenderFrameDrawDuplicated |
                        OutRunVR::RenderFrameEffectivePoseValid;
                    if (have)
                    {
                        candidateGameFrameId = before.frameId;
                        candidatePoseSequence = before.sourcePoseSequence;
                        candidateGamePresentQpc = before.presentQpc;
                        candidateCadenceRequestId =
                            before.reserved[OutRunVR::RenderFrameCadenceRequestIndex];
                    }
                    if (!have)
                        candidateRejectReason = "no-frame-state";
                    else if ((before.flags & OutRunVR::RenderFramePresentInFlight) != 0)
                        candidateRejectReason = "present-in-flight";
                    else if (before.state != OutRunVR::StereoSbsActive)
                        candidateRejectReason = "not-sbs-active";
                    else if (!before.frameId)
                        candidateRejectReason = "zero-frame-id";
                    else if (before.frameId == lastProcessedStereoFrame)
                        candidateRejectReason = "already-processed";
                    else if (!before.sourcePoseSequence)
                        candidateRejectReason = "zero-pose-sequence";
                    else if ((before.flags & need) != need)
                        candidateRejectReason = "incomplete-frame-flags";
                    else
                        candidateRejectReason = "candidate";

                    if (have &&
                        (before.flags & OutRunVR::RenderFramePresentInFlight) == 0 &&
                        before.state == OutRunVR::StereoSbsActive &&
                        before.frameId &&
                        before.frameId != lastProcessedStereoFrame &&
                        before.sourcePoseSequence &&
                        (before.flags & need) == need)
                    {
                        OutRunVR::SharedRenderFrameState candidate = before;
                        bool directFrame =
                            (candidate.flags &
                             OutRunVR::RenderFrameDirectGpuTransport) != 0;
                        bool candidateReady = directFrame;
                        CaptureStatus capture{};

                        LARGE_INTEGER cs{}, ce{};
                        QueryPerformanceCounter(&cs);
                        if (!directFrame && directTransportOnly)
                        {
                            candidateReady = false;
                            candidateRejectReason =
                                "direct-only-classic-rejected";
                        }
                        else if (!directFrame)
                        {
                            productionCaptureAttempted = true;
                            capture = R23Capture(compositor, 2);
                            capturedForTheater = capture;
                            candidateCaptureQpc = capture.lastPresentQpc;

                            // LastPresentTime is output-global. Require the
                            // complete OutRun client to be visible, then use
                            // the four-entry stable Frame.v2 history/QPC skew
                            // to identify the actual completed game Present.
                            // Dirty/move metadata cannot establish ownership.
                            const std::int64_t maxSkewTicks =
                                qpcFrequency.QuadPart > 0
                                ? qpcFrequency.QuadPart / 10 // 100 ms
                                : 0;
                            candidateReady =
                                R23SelectClassicFrameForCapture(
                                    renderFrames, capture,
                                    lastProcessedStereoFrame,
                                    need, candidate, maxSkewTicks);
                            if (candidateReady)
                            {
                                // This exact copied desktop image is now
                                // correlated to a completed classic SBS frame.
                                // Keep the receipt with the capture QPC/output
                                // generation so stale/pointer-only reuse can be
                                // cropped safely without consulting a newer
                                // unrelated Frame.v2 snapshot.
                                compositor.capturedLayoutKnown_ = true;
                                compositor.capturedLayoutSbs_ = true;
                                compositor.capturedLayoutPresentQpc_ =
                                    capture.lastPresentQpc;
                                compositor.capturedLayoutOutputGeneration_ =
                                    compositor.captureOutputGeneration_;
                                candidateGameFrameId = candidate.frameId;
                                candidatePoseSequence =
                                    candidate.sourcePoseSequence;
                                candidateGamePresentQpc =
                                    candidate.presentQpc;
                            }
                        }
                        QueryPerformanceCounter(&ce);
                        candidateCaptureMs = timings.Ms(cs, ce);
                        timings.capture.Add(candidateCaptureMs);

                        if (!directFrame && candidateCaptureQpc > 0 &&
                            qpcFrequency.QuadPart > 0)
                        {
                            LARGE_INTEGER qpcNow{};
                            QueryPerformanceCounter(&qpcNow);
                            if (qpcNow.QuadPart >= candidateCaptureQpc)
                            {
                                candidateCaptureAgeMs =
                                    static_cast<double>(
                                        qpcNow.QuadPart -
                                        candidateCaptureQpc) *
                                    1000.0 /
                                    static_cast<double>(
                                        qpcFrequency.QuadPart);
                            }
                        }

                        if (!candidateReady)
                        {
                            if (!directFrame && directTransportOnly)
                            {
                                candidateRejectReason =
                                    "direct-only-classic-rejected";
                            }
                            else if (!directFrame)
                            {
                                if (!capture.available)
                                    candidateRejectReason =
                                        "capture-unavailable";
                                else if (!capture.fullGameClientVisible)
                                    candidateRejectReason =
                                        "sbs-client-clipped";
                                else
                                    candidateRejectReason =
                                        "capture-frame-history-miss";
                            }
                        }
                        else
                        {
                            std::array<XrView, 2> history{};
                            if (!viewHistory.Find(
                                    candidate.sourcePoseSequence,
                                    history))
                            {
                                candidateReady = false;
                                candidateRejectReason =
                                    "pose-history-miss";
                            }
                        }

                        // DirectGPU already carries image, frameId, pose and
                        // resource generation in one ring entry. Classic SBS
                        // was re-selected from stable frame history above.
                        const bool same =
                            candidateReady &&
                            R23FrameUnchanged(
                                renderFrames, candidate);
                        if (candidateReady && !same)
                            candidateRejectReason =
                                "selected-frame-mutated";

                        bool committed = false;
                        if (same)
                        {
                            LARGE_INTEGER cms{}, cme{};
                            QueryPerformanceCounter(&cms);
                            committed = directFrame
                                ? R23CommitDirectAfterValidation(
                                    compositor, candidate)
                                : R23CommitClassicAfterValidation(
                                    compositor);
                            QueryPerformanceCounter(&cme);
                            candidateCommitCopyMs =
                                timings.Ms(cms, cme);
                            if (!committed)
                                candidateRejectReason =
                                    "commit-copy-failed";
                        }

                        if (committed)
                        {
                            // Do not publish an ACK here. The copy-time EVENT,
                            // not a successful projection, owns the producer slot
                            // until GPU completion is observed.
                            R23CopyMatchedViews(candidate, matchedViews);
                            matchedStereoValid = true;
                            matchedStereoFrameId = candidate.frameId;
                            matchedStereoPoseSequence =
                                candidate.sourcePoseSequence;
                            newStereoCommitted = true;
                            candidateRejectReason = "committed-pending-render";
                            if (candidate.presentQpc > 0 && qpcFrequency.QuadPart > 0)
                            {
                                LARGE_INTEGER consumedNow{};
                                QueryPerformanceCounter(&consumedNow);
                                if (consumedNow.QuadPart >= candidate.presentQpc)
                                    candidateConsumeAgeMs =
                                        static_cast<double>(consumedNow.QuadPart - candidate.presentQpc) *
                                        1000.0 / static_cast<double>(qpcFrequency.QuadPart);
                            }

                            // Do not replace the verified/display authority yet.
                            // The source becomes authoritative only after a new
                            // projection swapchain image was rendered
                            // successfully. Only a rejection before the next
                            // primary acquire preserves the old released pixels.
                            pendingBundlePublish = true;
                            pendingBundleFrame = candidate;
                            pendingBundleSource = directFrame
                                ? OutRunVrR23VerifiedBundle::SourceKind::DirectGpu
                                : OutRunVrR23VerifiedBundle::SourceKind::ClassicSbs;
                            pendingBundleCaptureQpc =
                                directFrame ? 0 : candidateCaptureQpc;
                        }
                    }

                    const ULONGLONG projectionNow = GetTickCount64();
                    const bool grace =
                        newStereoCommitted ||
                        (matchedStereoValid &&
                         compositor.HasStereoSource() &&
                         projectionNow >= lastStereoMatchMs &&
                         projectionNow - lastStereoMatchMs <= StereoGraceMs);
                    // T0/R47: while Gameplay remains active, never age
                    // out the last successfully released stereo projection.
                    // Presentation/session/reference-space transitions already
                    // invalidate this cache, so a producer stall freezes the
                    // last good stereo image instead of submitting a solid or
                    // empty compositor frame.
                    const bool cachedHold = cachedProjectionValid;

                    LARGE_INTEGER rs{}, re{}; QueryPerformanceCounter(&rs);

                    // R42: projection pixels are refreshed only when a new game
                    // source was committed (or when no released projection
                    // exists yet). Intermediate xrWaitFrame ticks resubmit the
                    // same released projection image without another pair of
                    // full-eye blits. R32 keeps the exact producer slot protected
                    // by the original async EVENT, so same-frame resubmission no
                    // longer needs the expensive SafeEye recovery path.
                    const bool hadCachedProjection = cachedProjectionValid;
                    const bool projectionRefreshNeeded =
                        newStereoCommitted || !cachedProjectionValid;
                    const auto& primaryPixels = OutRunVrPrimaryProjection::Pixels<XrSwapchain>;
                    const auto beforeWrite = primaryPixels.serial;
                    const bool refreshed = grace && projectionRefreshNeeded &&
                        R23RenderProjection(
                            compositor, matchedViews, pv,
                            matchedStereoFrameId,
                            matchedStereoPoseSequence);
                    // A partial or uncertified release on this handle replaces
                    // BOTH old subImages, even if the old view poses still match.
                    if (!refreshed && (beforeWrite != primaryPixels.serial ||
                        (cachedProjectionValid && !primaryPixels.Matches(cachedProjectionRelease,
                            cachedProjectionViews[0].subImage.swapchain,
                            cachedProjectionViews[1].subImage.swapchain))))
                    {
                        cachedProjectionValid = false;
                        cachedProjectionRenderedMs = 0;
                        cachedMenuProjectionValid = false;
                        matchedStereoValid = false; // retry via a validated candidate and new publication
                        OutRunVrR23VerifiedBundle::Invalidate();
                    }
                    if (refreshed)
                    {
                        ++R42ProjectionRefreshes;
                        projection.space = localSpace;
                        projection.viewCount = 2;
                        projection.views = pv.data();
                        layers[0] =
                            reinterpret_cast<const XrCompositionLayerBaseHeader*>(
                                &projection);
                        layerReady = true;
                        finalLayerKind = "projection-fresh";
                        frameFreshProjection = true;
                        cachedProjectionViews = pv;
                        cachedProjectionRelease = primaryPixels.serial;
                        cachedProjectionValid = true;
                        cachedProjectionFrameId = matchedStereoFrameId;
                        cachedProjectionPoseSequence =
                            matchedStereoPoseSequence;
                        // Track source freshness, not repeated XR redraws. This
                        // lets gameplay->menu/loading debounce expire normally.
                        if (newStereoCommitted || !hadCachedProjection)
                            cachedProjectionRenderedMs = projectionNow;
                        if (pendingBundlePublish)
                        {
                            skyNewBundle = true;
                            OutRunVrR23VerifiedBundle::Publish(
                                pendingBundleFrame,
                                pendingBundleSource,
                                pendingBundleCaptureQpc);
                            if (pendingBundleSource ==
                                OutRunVrR23VerifiedBundle::SourceKind::DirectGpu)
                            {
                                const std::uint32_t slot =
                                    pendingBundleFrame.reserved[
                                        OutRunVR::RenderFrameDirectSlotIndex];
                                const std::uint32_t generation =
                                    pendingBundleFrame.reserved[
                                        OutRunVR::RenderFrameDirectGenerationIndex];
                                if (slot < OutRunVR::RenderFrameRingSize &&
                                    generation != 0)
                                {
                                    skyNewDirectFrameId = pendingBundleFrame.frameId;
                                    R37BootstrapSubmittedFrame[slot] =
                                        pendingBundleFrame.frameId;
                                    R37BootstrapSubmittedGeneration[slot] =
                                        generation;
                                }
                            }
                            lastProcessedStereoFrame =
                                pendingBundleFrame.frameId;
                            lastStereoMatchMs = projectionNow;
                            candidateRejectReason = "displayed-fresh";
                            pendingBundlePublish = false;
                        }
                    }
                    else if (cachedProjectionValid && (grace || cachedHold))
                    {
                        projection.space = localSpace;
                        projection.viewCount = 2;
                        projection.views = cachedProjectionViews.data();
                        layers[0] =
                            reinterpret_cast<const XrCompositionLayerBaseHeader*>(
                                &projection);
                        layerReady = true;
                        finalLayerKind = "projection-cached";
                        frameCachedProjection = true;
                        ++R23CachedProjectionSubmits;
                        if (grace && !newStereoCommitted)
                        {
                            ++R42SameFrameProjectionReuses;
                            if (!R42FirstProjectionReuseLogged)
                            {
                                R42FirstProjectionReuseLogged = true;
                                std::cout
                                    << "[R42 projection-reuse] unchanged game frame reuses the released projection; duplicate per-XR-tick eye blits disabled.\n";
                            }
                        }

                        if (OutRunVrFileLoggingEnabled() &&
                            (R23LastCachedProjectionLogMs == 0 ||
                             projectionNow - R23LastCachedProjectionLogMs >=
                                R23CachedProjectionLogIntervalMs))
                        {
                            R23LastCachedProjectionLogMs = projectionNow;
                            std::cout
                                << "[R23 projection-hold] reusing last released stereo projection instead of theater/SBS fallback"
                                << " count=" << R23CachedProjectionSubmits
                                << " newFrame=" << (newStereoCommitted ? 1 : 0)
                                << " grace=" << (grace ? 1 : 0)
                                << " presentationGraceFrames="
                                << R23PresentationGraceFrames
                                << " sameFrameReuse="
                                << R42SameFrameProjectionReuses
                                << " sourceRefresh="
                                << R42ProjectionRefreshes
                                << "\n";
                        }
                    }
                    QueryPerformanceCounter(&re);
                    frameRenderMs += timings.Ms(rs, re);
                    timings.render.Add(timings.Ms(rs, re));

                    if (frameFreshProjection)
                    {
                        awaitingFirstGameplayStereo = false;
                        cachedMenuProjectionValid = false;
                    }

                    // If Gameplay was announced before a releasable stereo
                    // image, reuse only the exact last submitted LOCAL quad.
                    // The theater and projection swapchains are independent;
                    // this does not acquire, render, fetch or ACK a source.
                    if (!layerReady && directTransportOnly &&
                        awaitingFirstGameplayStereo && bootstrapQuad.Armed())
                    {
                        OutRunVR::SharedRenderFrameState owner{};
                        if (renderFrames.Read(owner))
                            quadTick = startupQuadTick(owner);
                        if (bootstrapQuad.TryHold(quadTick,
                            OutRunVrR23RuntimeHardening::SubmissionSerial.load(std::memory_order_acquire), quad))
                        {
                            layers[0] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&quad);
                            layerReady = true;
                            bootstrapQuadHeld = true;
                            finalLayerKind = "gameplay-bootstrap-local-quad";
                        }
                    }

                    // Classic recovery remains separate. A direct-only miss
                    // does not authorize a new desktop capture during START.
                    if (!layerReady && directTransportOnly)
                    {
                        finalLayerKind = "direct-only-no-classic-fallback";
                    }
                    else if (!layerReady)
                    {
                        LARGE_INTEGER cs{}, ce{}; QueryPerformanceCounter(&cs);
                        // A classic candidate may already have copied fresh
                        // desktop pixels this tick. Reuse them instead of
                        // reacquiring the full DXGI output; stale, pointer-only
                        // or absent captures retain the bounded retry path.
                        const CaptureStatus fallbackCapture =
                            OutRunVrTheaterCaptureReuse::MayReuseCapture(
                                productionCaptureAttempted,
                                capturedForTheater.available,
                                capturedForTheater.fresh)
                            ? capturedForTheater
                            : R23RefreshTheaterFallbackCapture(compositor);
                        QueryPerformanceCounter(&ce); timings.capture.Add(timings.Ms(cs, ce));

                        LARGE_INTEGER frs{}, fre{}; QueryPerformanceCounter(&frs);
                        // Recovery cropping belongs to the copied desktop
                        // image, not to whichever Frame.v2 snapshot happened
                        // to be read earlier this XR tick. Certify a fresh
                        // fallback capture against stable frame history; stale
                        // or pointer-only reuse may inherit only the receipt
                        // attached to that exact capture QPC/output generation.
                        const auto receiptMatchesCapture = [&]() noexcept {
                            return fallbackCapture.available &&
                                compositor.capturedLayoutKnown_ &&
                                compositor.capturedLayoutSbs_ &&
                                compositor.capturedLayoutPresentQpc_ > 0 &&
                                compositor.capturedLayoutPresentQpc_ ==
                                    fallbackCapture.lastPresentQpc &&
                                compositor.capturedLayoutOutputGeneration_ ==
                                    compositor.captureOutputGeneration_;
                        };
                        if (fallbackCapture.available &&
                            fallbackCapture.fresh &&
                            !receiptMatchesCapture())
                        {
                            OutRunVR::SharedRenderFrameState layoutFrame{};
                            const std::int64_t layoutSkewTicks =
                                qpcFrequency.QuadPart > 0
                                ? qpcFrequency.QuadPart / 10
                                : 0;
                            if (R23SelectClassicFrameForCapture(
                                    renderFrames, fallbackCapture, 0u,
                                    need, layoutFrame, layoutSkewTicks))
                            {
                                compositor.capturedLayoutKnown_ = true;
                                compositor.capturedLayoutSbs_ = true;
                                compositor.capturedLayoutPresentQpc_ =
                                    fallbackCapture.lastPresentQpc;
                                compositor.capturedLayoutOutputGeneration_ =
                                    compositor.captureOutputGeneration_;
                            }
                        }
                        const bool fallbackSourceIsSbs =
                            receiptMatchesCapture();
                        if (fallbackCapture.available &&
                            R23RenderTheater(compositor, viewSpace, localSpace,
                                fs.predictedDisplayTime, quad, fallbackSourceIsSbs))
                        {
                            layers[0] =
                                reinterpret_cast<const XrCompositionLayerBaseHeader*>(&quad);
                            layerReady = true;
                            finalLayerKind = fallbackSourceIsSbs
                                ? "recovery-left-eye-theater"
                                : "recovery-full-mono-theater";
                            ++R23GameplayTheaterFallbacks;
                            const ULONGLONG now = GetTickCount64();
                            if (OutRunVrFileLoggingEnabled() &&
                                (R23LastGameplayFallbackLogMs == 0 ||
                                 now - R23LastGameplayFallbackLogMs >= 5000))
                            {
                                R23LastGameplayFallbackLogMs = now;
                                std::cout
                                    << "[R23 fallback] no reusable stereo projection remained; using "
                                    << (fallbackSourceIsSbs ? "left-eye SBS crop" : "full-width mono")
                                    << " LOCAL-fixed theater until fresh stereo returns"
                                    << " count=" << R23GameplayTheaterFallbacks
                                    << " productionAttempted=" << (productionCaptureAttempted ? 1 : 0)
                                    << "\n";
                            }
                        }
                        QueryPerformanceCounter(&fre);
                        frameRenderMs += timings.Ms(frs, fre);
                        timings.render.Add(timings.Ms(frs, fre));
                    }
                }
                else
                {
                    LARGE_INTEGER cs{}, ce{}; QueryPerformanceCounter(&cs);
                    const CaptureStatus capture = R23Capture(compositor);
                    QueryPerformanceCounter(&ce); timings.capture.Add(timings.Ms(cs, ce));
                    LARGE_INTEGER rs{}, re{}; QueryPerformanceCounter(&rs);

                    // R43: keep the efficient projection-layer menu, but anchor
                    // it in LOCAL space. R41 intentionally used VIEW space and
                    // therefore followed the headset exactly. Both eyes still
                    // receive identical desktop pixels and zero virtual IPD;
                    // only the reference space changes so the menu remains at
                    // the recentered world orientation while the head moves.
                    // A title->selector or selector->title transition changes
                    // authored optical aspect even if Desktop Duplication
                    // reports an unchanged/stale source frame. Do not reuse
                    // the previous state's cached two-eye menu projection.
                    const std::uint32_t clientGameState = shared.GameState();
                    // Refresh the bounded game-adjacent INI cache even when
                    // Desktop Duplication has no new pixels. A saved F11 size
                    // change must recompose the same captured menu image.
                    const bool currentMenuLetterbox =
                        R23GameMenuIsLetterboxed(compositor.hwnd_);
                    const std::uint64_t currentMenuCaptureGeneration =
                        compositor.captureOutputGeneration_;
                    const bool currentMenuViewsValid =
                        vc >= 2 &&
                        (vs.viewStateFlags & neededViews) == neededViews;
                    const auto sameFov = [](const XrFovf& a,
                        const XrFovf& b) noexcept {
                        constexpr float epsilon = 1.0e-5f;
                        const float values[]{
                            a.angleLeft, a.angleRight, a.angleDown, a.angleUp,
                            b.angleLeft, b.angleRight, b.angleDown, b.angleUp
                        };
                        for (const float value : values)
                            if (!std::isfinite(value))
                                return false;
                        return std::fabs(a.angleLeft - b.angleLeft) <= epsilon &&
                            std::fabs(a.angleRight - b.angleRight) <= epsilon &&
                            std::fabs(a.angleDown - b.angleDown) <= epsilon &&
                            std::fabs(a.angleUp - b.angleUp) <= epsilon;
                    };
                    const bool menuFovChanged =
                        cachedMenuProjectionValid &&
                        cachedMenuSourceFovValid &&
                        currentMenuViewsValid &&
                        (!sameFov(cachedMenuSourceFov[0], views[0].fov) ||
                         !sameFov(cachedMenuSourceFov[1], views[1].fov));
                    if (cachedMenuGameState != clientGameState ||
                        cachedMenuScale != R23ConfiguredMenuScale ||
                        cachedMenuCaptureGeneration !=
                            currentMenuCaptureGeneration)
                    {
                        cachedMenuGameState = clientGameState;
                        cachedMenuScale = R23ConfiguredMenuScale;
                        cachedMenuCaptureGeneration =
                            currentMenuCaptureGeneration;
                        cachedMenuProjectionValid = false;
                        cachedMenuSourceFovValid = false;
                    }
                    // Review 01490: an accepted letterbox-only config change
                    // changes title/menu source UVs even when menu scale,
                    // game state and Desktop Duplication pixel freshness stay
                    // unchanged. A valid FOV-only change also recomposes the
                    // retained source pixels so the shared LOCAL menu remains
                    // contained by the current binocular intersection.
                    const bool letterboxPolicyChanged =
                        cachedMenuProjectionValid &&
                        cachedMenuLetterbox != currentMenuLetterbox;
                    // A flat front-end is an object/layer, not an XR camera.
                    // The old path wrote menuProjectionAnchor into
                    // XrCompositionLayerProjectionView::pose for both eyes.
                    // ProjectionView::pose describes the VIEW pose, so this
                    // could place the already-rasterized 2D image in an
                    // eye-dependent corner. Submit the captured game client as
                    // one LOCAL-space quad instead; OpenXR owns binocular
                    // placement and both eyes see the same centred 2D plane.
                    // This same path also covers post-race restart/title/menu.
                    OutRunVR::SharedRenderFrameState menuMirrorFrame{};
                    const bool haveMenuOwner = renderFrames.Read(menuMirrorFrame);
                    const bool haveMenuMirrorFrame =
                        haveMenuOwner &&
                        menuMirrorFrame.presentationMode ==
                            OutRunVR::PresentationTheater &&
                        (menuMirrorFrame.flags &
                            OutRunVR::RenderFramePresentInFlight) == 0;
                    // One sample per real theater entry, not per capture,
                    // scale, title/selector, cached frame or stereo grace tick.
                    // Do not use startupBasisPending(): a committed F10 needs
                    // a visible LOCAL submission before the IPC ID can clear.
                    {
                        using namespace OutRunVrR26RecenterHardening;
                        theaterState = clientGameState;
                        constexpr auto trackedHead = R45MenuAnchorFlags |
                            XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT | XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
                        const auto trackedViews = neededViews |
                            XR_VIEW_STATE_ORIENTATION_TRACKED_BIT | XR_VIEW_STATE_POSITION_TRACKED_BIT;
                        const bool manual = PendingGameRequestId.load(std::memory_order_acquire) != 0;
                        const bool ready = running && !exitRequested && state == XR_SESSION_STATE_FOCUSED &&
                            fs.shouldRender == XR_TRUE && fs.predictedDisplayTime > 0 &&
                            waitResult == XR_SUCCESS && beginResult == XR_SUCCESS &&
                            headResult == XR_SUCCESS && viewsResult == XR_SUCCESS && vc == 2 &&
                            (head.locationFlags & trackedHead) == trackedHead &&
                            (vs.viewStateFlags & trackedViews) == trackedViews &&
                            session == OutRunVrFinalTest::Session && localSpace == OutRunVrFinalTest::LocalSpace &&
                            !PendingFocusRecenter && !PendingApplicationRecenter.load(std::memory_order_acquire) &&
                            (!manual || ApplicationRecenterAppliedForPendingGameRequest()) &&
                            (pendingReferenceSpaceChanges.empty() || menuProjectionAnchorValid);
                        // A fresh desktop alone is not a game Present. Keep the
                        // provisional plane visible on a torn read, R13's
                        // zero-time reset marker, failed Present or last race
                        // pair. A real mono menu also uses frameId zero.
                        const auto generation = ApplicationSpaceGeneration.load(std::memory_order_acquire);
                        const bool needsClaim = theaterCenter.pending || refreshMenuAnchorAfterLocate ||
                            theaterCenter.space != localSpace || theaterCenter.generation != generation;
                        const bool liveMenu = needsClaim && ready && !manual &&
                            requestedPresentation == OutRunVR::PresentationTheater &&
                            OutRunVrTheaterCenter::IsMenu(clientGameState) &&
                            publishedClientPid == gamePid && gamePid != 0 && capture.available && capture.fresh &&
                            haveMenuMirrorFrame && menuMirrorFrame.clientPid == gamePid &&
                            menuMirrorFrame.presentQpc > 0 &&
                            menuMirrorFrame.failureReason != OutRunVR::StereoFailurePresentFailed &&
                            menuMirrorFrame.state != OutRunVR::StereoSbsActive &&
                            R23MenuCenterCaptureMatches(compositor, renderFrames, menuMirrorFrame);
                        theaterBlocked = !theaterCenter.Prepare(localSpace,
                            generation,
                            refreshMenuAnchorAfterLocate, ready, manual, liveMenu, head.pose);
                        if (!theaterBlocked)
                        {
                            theaterCenter.Bind(compositor);
                            theaterSampled = theaterCenter.sampled;
                            theaterCandidate = theaterCenter.candidate;
                            menuProjectionAnchor = theaterCenter.center;
                            menuProjectionAnchorValid = true;
                            refreshMenuAnchorAfterLocate = false;
                        }
                    }
                    if (!theaterBlocked && capture.available &&
                        R23RenderTheater(
                            compositor, viewSpace, localSpace,
                            fs.predictedDisplayTime, quad, false,
                            clientGameState,
                            haveMenuMirrorFrame ? &menuMirrorFrame : nullptr))
                    {
                        cachedMenuProjectionValid = false;
                        cachedMenuSourceFovValid = false;
                        cachedMenuLetterbox = currentMenuLetterbox;
                        if (directTransportOnly && haveMenuOwner &&
                            presentation == OutRunVR::PresentationTheater)
                        {
                            menuQuadCandidate = true;
                            quadTick = startupQuadTick(menuMirrorFrame);
                        }
                        layers[0] =
                            reinterpret_cast<const XrCompositionLayerBaseHeader*>(
                                &quad);
                        layerReady = true;
                        finalLayerKind = capture.fresh
                            ? "menu-local-fixed-quad-fresh"
                            : "menu-local-fixed-quad-cached";
                    }
                    QueryPerformanceCounter(&re);
                    frameRenderMs += timings.Ms(rs, re);
                    timings.render.Add(timings.Ms(rs, re));
                }
            }

            end.layerCount = layerReady ? 1 : 0;
            end.layers = layerReady ? layers : nullptr;
            const R23FinalCounters finalBefore =
                R23ReadFinalCounters();
            OutRunVrR24BlackScreenGuard::IntentionalMonoProjection.store(
                intentionalMonoProjection, std::memory_order_release);
            LARGE_INTEGER es{}, ee{};
            const std::uint64_t submissionSerialBefore =
                OutRunVrR23RuntimeHardening::SubmissionSerial.load(
                    std::memory_order_acquire);
            QueryPerformanceCounter(&es);
            // Ordinary hold rejection or expiry retains R26/R24's safety
            // fallback. Only an invalid or pending spatial origin fences it.
            // Mid-race origin loss clears awaitingFirstGameplayStereo when caches
            // are invalidated. Until the next tracked origin (or an applied F10),
            // R26 must not latch a VALID-only inferred seat for later frames.
            const bool emptyStartup = !layerReady && directTransportOnly &&
                presentation == OutRunVR::PresentationGameplay && fs.shouldRender == XR_TRUE &&
                (spatialCachesInvalidatedThisFrame || needTrackedRaceOrigin ||
                 (awaitingFirstGameplayStereo && startupBasisPending()));
            if (emptyStartup) finalLayerKind = "direct-empty-spatial-change";
            // A zero layer sent through normal R26/R24 may be rebuilt
            // with a stale or untracked anchor. Keep ACK retirement but
            // do not let fallback bypass the theater tracking gate.
            if (theaterBlocked) finalLayerKind = "theater-wait-tracked-local";
            const XrResult endResult = (emptyStartup || theaterBlocked)
                ? OutRunVrR32DirectSubmit::EndEmptyStartupFrame(session, &end)
                : OutRunVrR32DirectSubmit::EndFrame(
                    session, &end, fs.shouldRender == XR_TRUE);
            QueryPerformanceCounter(&ee);
            const std::uint64_t submissionSerialAfter =
                OutRunVrR23RuntimeHardening::SubmissionSerial.load(
                    std::memory_order_acquire);
            OutRunVrR24BlackScreenGuard::IntentionalMonoProjection.store(
                false, std::memory_order_release);
            const R23FinalCounters finalAfter =
                R23ReadFinalCounters();
            const char* actualFinalLayerKind =
                R23ActualFinalKind(
                    finalBefore, finalAfter, finalLayerKind);
            const std::uint32_t actualSubmittedFrameId =
                OutRunVrR23RuntimeHardening::LastSubmittedFrameId.load(
                    std::memory_order_acquire);
            const std::uint32_t actualSubmittedSourceKind =
                OutRunVrR23RuntimeHardening::LastSubmittedKind.load(
                    std::memory_order_acquire);
            const bool actualSubmittedLayer =
                OutRunVrR23RuntimeHardening::LastSubmittedLayer.load(
                    std::memory_order_acquire);
            // A zero/failed/different submission, including first stereo,
            // terminates the chain. Held ticks never reset the 500 ms budget.
            bootstrapQuad.Observe(quadTick, quad,
                { endResult, submissionSerialBefore, submissionSerialAfter, actualSubmittedLayer,
                  OutRunVrFinalTest::LastSubmittedInLocal, actualFinalLayerKind == finalLayerKind,
                  actualSubmittedFrameId, actualSubmittedSourceKind },
                menuQuadCandidate, bootstrapQuadHeld);
            const bool primaryTheaterReceipt = presentation == OutRunVR::PresentationTheater &&
                layerReady && endResult == XR_SUCCESS && submissionSerialAfter == submissionSerialBefore + 1 &&
                actualSubmittedLayer && OutRunVrFinalTest::LastSubmittedInLocal &&
                finalLayerKind == actualFinalLayerKind;
            theaterCenter.Finish(primaryTheaterReceipt);
            // Retry a failed first menu at the same pose while tracking holds.
            // Only a proved zero-layer proposal may be sampled again after
            // tracking loss. Any visible fallback or uncertain receipt fixes it.
            if (theaterSampled) unseenTheaterProposal = theaterCandidate;
            if (unseenTheaterProposal)
            {
                constexpr auto headBits = XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT |
                    XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
                constexpr auto eyeBits = XR_VIEW_STATE_ORIENTATION_TRACKED_BIT |
                    XR_VIEW_STATE_POSITION_TRACKED_BIT;
                if (presentation != OutRunVR::PresentationTheater || !theaterCenter.proposed ||
                    endResult != XR_SUCCESS || submissionSerialAfter != submissionSerialBefore + 1 ||
                    actualSubmittedLayer)
                    unseenTheaterProposal = false;
                else if (waitResult == XR_SUCCESS && beginResult == XR_SUCCESS &&
                    fs.predictedDisplayTime > 0 &&
                    ((headResult == XR_SUCCESS && (head.locationFlags & headBits) != headBits) ||
                     (viewsResult == XR_SUCCESS && vc == 2 && (vs.viewStateFlags & eyeBits) != eyeBits)))
                {
                    unseenTheaterProposal = false;
                    // Tracking loss is not a LOCAL basis change: only retry the
                    // unseen sample. A real space event still sets the refresh flag.
                    theaterCenter.RetryUnseenSample();
                }
            }
            if (fieldHost.SkySinkReady())
            {
                const bool skyReceipt = endResult == XR_SUCCESS &&
                    submissionSerialAfter == submissionSerialBefore + 1;
                const bool freshDirect = R23FieldHostLog::FreshSkyReceipt(
                    fs.shouldRender == XR_TRUE, skyReceipt, actualSubmittedLayer,
                    frameFreshProjection, frameCachedProjection, skyNewDirectFrameId,
                    actualSubmittedFrameId, actualSubmittedSourceKind ==
                        static_cast<std::uint32_t>(OutRunVrR23VerifiedBundle::SourceKind::DirectGpu));
                // A redraw from old stereo pixels is reused too, even when
                // it did not go through the explicit cached projection path.
                const bool reusedPixels = frameCachedProjection ||
                    (frameFreshProjection && !skyNewBundle);
                fieldHost.SkyReceipt(shared.GameState(),
                    requestedPresentation == OutRunVR::PresentationGameplay,
                    fs.predictedDisplayTime,hostSequence,fs.shouldRender,skyReceipt,
                    actualSubmittedFrameId,actualSubmittedSourceKind,actualSubmittedLayer,
                    actualFinalLayerKind,static_cast<int>(endResult),freshDirect,reusedPixels);
            }
            // A retry commits the original proposal without sampling again.
            // Only an actual primary LOCAL submission completes that receipt.
            if (primaryTheaterReceipt && !theaterCenter.pending)
                fieldHost.NotePrimaryMenu(theaterCandidate, theaterCenter.returning);
            if (fieldHost)
            {
                if (theaterSampled || theaterBlocked != theaterWaiting ||
                    (theaterCandidate && primaryTheaterReceipt))
                {
                    theaterWaiting = theaterBlocked;
                    const bool fallback = finalAfter.anchoredLocal != finalBefore.anchoredLocal;
                    const bool submitted = primaryTheaterReceipt ||
                        (fallback && endResult == XR_SUCCESS && actualSubmittedLayer &&
                         submissionSerialAfter == submissionSerialBefore + 1 &&
                         OutRunVrFinalTest::LastSubmittedInLocal);
                    const auto pose = !submitted ? XrPosef{} : (primaryTheaterReceipt ? quad.pose :
                        OutRunVrTheaterCenter::Plane(theaterCenter.center, 1.5f));
                    // Keep the original 19 columns. Append the same-frame
                    // heading policy, VIEW-in-LOCAL and LOCAL-in-natural
                    // orientations. The latter is not VD's overlay transform.
                    const auto& origin = OutRunVrR26RecenterHardening::NaturalFromApplication.orientation;
                    fieldHost.Row("theater_center", fs.predictedDisplayTime, hostSequence,
                        theaterState, theaterCenter.generation, theaterCenter.returning,
                        theaterBlocked, theaterSampled, theaterCandidate, actualFinalLayerKind,
                        submitted, pose.position.x, pose.position.y, pose.position.z,
                        pose.orientation.x, pose.orientation.y, pose.orientation.z, pose.orientation.w,
                        theaterCenter.keepHeading, head.pose.orientation.x, head.pose.orientation.y,
                        head.pose.orientation.z, head.pose.orientation.w,
                        origin.x, origin.y, origin.z, origin.w);
                }
                fieldHost.StartHandoff(requestedPresentation == OutRunVR::PresentationGameplay,
                    fs.predictedDisplayTime,hostSequence,static_cast<unsigned>(requestedPresentation),
                    static_cast<unsigned>(presentation),fs.shouldRender,
                    submissionSerialAfter != submissionSerialBefore,
                    actualSubmittedFrameId,actualSubmittedSourceKind,actualSubmittedLayer,
                    actualFinalLayerKind,static_cast<int>(endResult));
                const auto gen = OutRunVrR26RecenterHardening::ApplicationSpaceGeneration.load(std::memory_order_acquire);
                const std::array<std::uint64_t, 9> key{{fieldTransition, gen,
                    static_cast<std::uint64_t>(state), fs.shouldRender == XR_TRUE ? 1ULL : 0ULL,
                    head.locationFlags, vs.viewStateFlags, vc,
                    static_cast<std::uint64_t>(requestedPresentation), static_cast<std::uint64_t>(presentation)}};
                const auto nowMs = GetTickCount64();
                const bool baseline = fieldHost.poseBaselineRows < 96 && nowMs >= fieldHost.nextPoseBaselineMs;
                if (!fieldHost.sampleSeen || fieldHost.sampleKey != key || baseline)
                {
                    if (baseline) { ++fieldHost.poseBaselineRows; fieldHost.nextPoseBaselineMs = nowMs + 2000; }
                    fieldHost.sampleSeen = true;
                    fieldHost.sampleKey = key;
                    fieldHost.Row("pose_basis", fs.predictedDisplayTime, fieldTransition, gen,
                        static_cast<int>(state), fs.shouldRender, head.locationFlags, vs.viewStateFlags, vc,
                        static_cast<unsigned>(requestedPresentation), static_cast<unsigned>(presentation),
                        hostSequence, actualSubmittedFrameId, actualSubmittedSourceKind,
                        actualFinalLayerKind, actualSubmittedLayer,
                        menuProjectionAnchorValid,
                        head.pose.position.x, head.pose.position.y, head.pose.position.z,
                        head.pose.orientation.x, head.pose.orientation.y, head.pose.orientation.z, head.pose.orientation.w,
                        menuProjectionAnchor.position.x, menuProjectionAnchor.position.y, menuProjectionAnchor.position.z,
                        menuProjectionAnchor.orientation.x, menuProjectionAnchor.orientation.y,
                        menuProjectionAnchor.orientation.z, menuProjectionAnchor.orientation.w);
                }
            }
            R23Pixels.NoteFinalSubmission(
                submissionSerialBefore, submissionSerialAfter);
            CheckXr(endResult, "xrEndFrame");
            if (OutRunVrFileLoggingEnabled())
            {
                static std::uint64_t fullTraceXrTick = 0;
                ++fullTraceXrTick;
                LARGE_INTEGER fullTraceQpc{};
                QueryPerformanceCounter(&fullTraceQpc);
                const ULONGLONG fullTraceTickMs = GetTickCount64();
                std::ostringstream fullTraceFrame;
                fullTraceFrame
                    << "[VR TRACE XR FRAME FULL]"
                    << " tick=" << fullTraceXrTick
                    << " qpc=" << fullTraceQpc.QuadPart
                    << " tickMs=" << fullTraceTickMs
                    << " sessionState=" << static_cast<unsigned>(state)
                    << " hostSequence=" << hostSequence
                    << " endFrameResult=" << static_cast<int>(endResult)
                    << " refSpacePending="
                    << (pendingReferenceSpaceChanges.empty() ? 0 : 1)
                    << " refSpaceChangeTime=" << (pendingReferenceSpaceChanges.empty() ? 0 :
                        pendingReferenceSpaceChanges.front().when)
                    << " headFlags=0x" << std::hex
                    << static_cast<unsigned long long>(head.locationFlags)
                    << std::dec
                    << " headPos=" << head.pose.position.x << ","
                    << head.pose.position.y << "," << head.pose.position.z
                    << " headOri=" << head.pose.orientation.x << ","
                    << head.pose.orientation.y << ","
                    << head.pose.orientation.z << ","
                    << head.pose.orientation.w
                    << " viewStateFlags=0x" << std::hex
                    << static_cast<unsigned long long>(vs.viewStateFlags)
                    << std::dec
                    << " predictedDisplayTime=" << fs.predictedDisplayTime
                    << " predictedDisplayPeriod=" << fs.predictedDisplayPeriod
                    << " shouldRender=" << (fs.shouldRender == XR_TRUE ? 1 : 0)
                    << " viewCount=" << vc
                    << " presentation=" << static_cast<unsigned>(presentation)
                    << " candidateFrameId=" << candidateGameFrameId
                    << " candidatePoseSequence=" << candidatePoseSequence
                    << " matchedValid=" << (matchedStereoValid ? 1 : 0)
                    << " matchedFrameId=" << matchedStereoFrameId
                    << " matchedPoseSequence=" << matchedStereoPoseSequence
                    << " cachedValid=" << (cachedProjectionValid ? 1 : 0)
                    << " cachedFrameId=" << cachedProjectionFrameId
                    << " cachedPoseSequence=" << cachedProjectionPoseSequence
                    << " lastProcessedFrameId=" << lastProcessedStereoFrame
                    << " rejectReason=" << candidateRejectReason
                    << " requestedLayer=" << finalLayerKind
                    << " actualFinal=" << actualFinalLayerKind
                    << " actualFrameId=" << actualSubmittedFrameId
                    << " actualSourceKind=" << actualSubmittedSourceKind
                    << " actualLayer=" << (actualSubmittedLayer ? 1 : 0)
                    << " r19ReceiptSerial="
                    << OutRunVrSbsCaptureOverride::LastEndFrameReceiptSerial
                    << " r19Replaced="
                    << (OutRunVrSbsCaptureOverride::LastEndFrameReceiptReplaced ? 1 : 0)
                    << " r19Projection="
                    << (OutRunVrSbsCaptureOverride::LastEndFrameReceiptProjection ? 1 : 0)
                    << " r19FrameId="
                    << OutRunVrSbsCaptureOverride::LastEndFrameReceiptFrameId
                    << " r19PoseSequence="
                    << OutRunVrSbsCaptureOverride::LastEndFrameReceiptPoseSequence
                    << " r19LayerCount="
                    << OutRunVrSbsCaptureOverride::LastEndFrameReceiptLayerCount
                    << " r19Result="
                    << static_cast<int>(
                        OutRunVrSbsCaptureOverride::LastEndFrameReceiptResult)
                    << " submissionSerialBefore=" << submissionSerialBefore
                    << " submissionSerialAfter=" << submissionSerialAfter
                    << " receiptAdvanced="
                    << (submissionSerialAfter > submissionSerialBefore ? 1 : 0)
                    << " layerReady=" << (layerReady ? 1 : 0)
                    << " freshProjection=" << (frameFreshProjection ? 1 : 0)
                    << " cachedProjection=" << (frameCachedProjection ? 1 : 0)
                    << " intentionalMono=" << (intentionalMonoProjection ? 1 : 0)
                    << " captureMs=" << candidateCaptureMs
                    << " copyMs=" << candidateCommitCopyMs
                    << " renderMs=" << frameRenderMs
                    << " xrWaitMs=" << xrWaitFrameMs
                    << "\n";
                OutRunVrEmitFullTrace(fullTraceFrame.str());
                if (vc >= 2)
                {
                    for (int eye = 0; eye < 2; ++eye)
                    {
                        const auto& live = views[eye];
                        const bool submittedProjectionValid =
                            frameFreshProjection || frameCachedProjection;
                        const auto* submitted =
                            frameCachedProjection
                                ? &cachedProjectionViews[eye]
                                : (frameFreshProjection ? &pv[eye] : nullptr);
                        const std::uint32_t submittedSourceFrameId =
                            frameCachedProjection
                                ? cachedProjectionFrameId
                                : (frameFreshProjection
                                    ? matchedStereoFrameId : 0);
                        const std::uint32_t submittedSourcePoseSequence =
                            frameCachedProjection
                                ? cachedProjectionPoseSequence
                                : (frameFreshProjection
                                    ? matchedStereoPoseSequence : 0);
                        std::ostringstream fullTraceEye;
                        fullTraceEye
                            << "[VR TRACE XR EYE FULL]"
                            << " tick=" << fullTraceXrTick
                            << " eye=" << eye
                            << " livePos=" << live.pose.position.x << ","
                            << live.pose.position.y << "," << live.pose.position.z
                            << " liveOri=" << live.pose.orientation.x << ","
                            << live.pose.orientation.y << ","
                            << live.pose.orientation.z << ","
                            << live.pose.orientation.w
                            << " liveFov=" << live.fov.angleLeft << ","
                            << live.fov.angleRight << ","
                            << live.fov.angleUp << "," << live.fov.angleDown
                            << " submittedValid="
                            << (submittedProjectionValid && submitted ? 1 : 0)
                            << " submittedSource="
                            << (frameCachedProjection ? "CACHED" :
                                (frameFreshProjection ? "FRESH" : "NONE"))
                            << " sourceFrameId=" << submittedSourceFrameId
                            << " sourcePoseSequence="
                            << submittedSourcePoseSequence
                            << " submittedPos="
                            << (submitted ? submitted->pose.position.x : 0.0f) << ","
                            << (submitted ? submitted->pose.position.y : 0.0f) << ","
                            << (submitted ? submitted->pose.position.z : 0.0f)
                            << " submittedOri="
                            << (submitted ? submitted->pose.orientation.x : 0.0f) << ","
                            << (submitted ? submitted->pose.orientation.y : 0.0f) << ","
                            << (submitted ? submitted->pose.orientation.z : 0.0f) << ","
                            << (submitted ? submitted->pose.orientation.w : 0.0f)
                            << " submittedFov="
                            << (submitted ? submitted->fov.angleLeft : 0.0f) << ","
                            << (submitted ? submitted->fov.angleRight : 0.0f) << ","
                            << (submitted ? submitted->fov.angleUp : 0.0f) << ","
                            << (submitted ? submitted->fov.angleDown : 0.0f)
                            << " arrayIndex="
                            << (submitted ? submitted->subImage.imageArrayIndex : 0u)
                            << " rect="
                            << (submitted ? submitted->subImage.imageRect.offset.x : 0)
                            << ","
                            << (submitted ? submitted->subImage.imageRect.offset.y : 0)
                            << ","
                            << (submitted ? submitted->subImage.imageRect.extent.width : 0)
                            << ","
                            << (submitted ? submitted->subImage.imageRect.extent.height : 0)
                            << "\n";
                        OutRunVrEmitFullTrace(fullTraceEye.str());
                    }
                }
            }
            const double endFrameMs = timings.Ms(es, ee);
            timings.end.Add(endFrameMs);
            cadence.NoteFrame(frameFreshProjection,
                frameCachedProjection, layerReady,
                candidateCadenceRequestId);
            if (OutRunVrFileLoggingEnabled())
            {
                pipelineWindow.Note(candidateRejectReason,
                    actualFinalLayerKind, candidateCaptureMs,
                    candidateCommitCopyMs, frameRenderMs, endFrameMs);
            }
            // Only the frame confirmed by the xrEndFrame interception is joined.
            // A stale newest candidate is never described as XR-submitted.
            if (pacingLog.is_open())
            {
                ++pacingXrTick;
                OutRunVrR23VerifiedBundle::Snapshot submitted{};
                const bool haveSubmitted =
                    OutRunVrR23VerifiedBundle::ReadFresh(submitted);
                if (actualSubmittedLayer && actualSubmittedFrameId &&
                    haveSubmitted && submitted.frameId == actualSubmittedFrameId &&
                    submitted.frame.frameId == actualSubmittedFrameId)
                {
                    const auto& frame = submitted.frame;
                    OutRunVR::Pacing::Sample sample{};
                    sample.xrTick = pacingXrTick;
                    sample.frameId = actualSubmittedFrameId;
                    sample.runGeneration = frame.reserved[
                        OutRunVR::RenderFrameRunGenerationIndex];
                    sample.cached = !frameFreshProjection;
                    sample.gameRenderMs = OutRunVR::Pacing::DurationMs(
                        OutRunVR::Pacing::ReadQpc(frame, OutRunVR::Pacing::BeginLo),
                        frame.presentQpc, qpcFrequency.QuadPart);
                    sample.gamePresentMs = OutRunVR::Pacing::DurationMs(
                        frame.presentQpc,
                        OutRunVR::Pacing::ReadQpc(frame, OutRunVR::Pacing::PublishLo),
                        qpcFrequency.QuadPart);
                    if (!sample.cached &&
                        candidateGameFrameId == actualSubmittedFrameId)
                    {
                        sample.presentToConsumeMs = candidateConsumeAgeMs;
                        sample.hostCaptureMs = candidateCaptureMs;
                        sample.hostCopyMs = candidateCommitCopyMs;
                    }
                    sample.hostRenderMs = frameRenderMs;
                    sample.xrWaitMs = xrWaitFrameMs;
                    sample.xrEndMs = endFrameMs;
                    pacingBuffer.Push(sample);
                }
                if (pacingBuffer.Size() >= 64)
                    pacingBuffer.Drain([&](const OutRunVR::Pacing::Sample& s) {
                        pacingLog << s.xrTick << ',' << s.runGeneration << ','
                            << s.frameId << ',' << (s.cached ? 1 : 0) << ','
                            << s.gameRenderMs << ',' << s.gamePresentMs << ','
                            << s.presentToConsumeMs << ',' << s.hostCaptureMs << ','
                            << s.hostCopyMs << ',' << s.hostRenderMs << ','
                            << s.xrWaitMs << ',' << s.xrEndMs << '\n';
                    });
            }

            const ULONGLONG pipelineNowMs = GetTickCount64();
            if (OutRunVrFileLoggingEnabled() &&
                (lastPipelineTelemetryMs == 0 ||
                 pipelineNowMs - lastPipelineTelemetryMs >= 5000))
            {
                lastPipelineTelemetryMs = pipelineNowMs;
                OutRunVrR23VerifiedBundle::Snapshot bundle{};
                const bool haveBundle =
                    OutRunVrR23VerifiedBundle::Read(bundle);
                const long long bundleAgeMs =
                    haveBundle && bundle.publishedAtMs &&
                    pipelineNowMs >= bundle.publishedAtMs
                    ? static_cast<long long>(
                        pipelineNowMs - bundle.publishedAtMs)
                    : -1;
                const std::string gameBuildTag =
                    haveBundle ? R23GameBuildTag(bundle.frame) :
                    std::string("unknown");
                const DWORD hostPid = GetCurrentProcessId();
                const DWORD activeGamePid = gamePid;
                std::ostringstream pipelineLine;
                pipelineLine
                    << "[R23 pipeline] hostBuild=" << OUTRUN_VR_BUILD_SHA
                    << " gameBuild=" << gameBuildTag
                    << " hostPid=" << hostPid
                    << " gamePid=" << activeGamePid
                    << " runKey=" << hostPid << "-" << activeGamePid
                    << " gameFrameId=" << candidateGameFrameId
                    << " gamePresentQpc=" << candidateGamePresentQpc
                    << " captureQpc=" << candidateCaptureQpc
                    << " captureAgeMs=" << candidateCaptureAgeMs
                    << " committedFrameId=" << lastProcessedStereoFrame
                    << " skipReleased=" << directRetirement.released
                    << " skipDeferred=" << directRetirement.deferred
                    << " skipRetried=" << directRetirement.retried
                    << " skipPendingMask=" << directRetirement.retryMask
                    << " discardWindows=" << directRetirement.discarded
                    << " sourcePoseSequence=" << candidatePoseSequence
                    << " rejectReason=" << candidateRejectReason
                    << " requestedLayer=" << finalLayerKind
                    << " actualFinal=" << actualFinalLayerKind
                    << " actualFrameId=" << actualSubmittedFrameId
                    << " actualSourceKind=" << actualSubmittedSourceKind
                    << " actualLayer=" << (actualSubmittedLayer ? 1 : 0)
                    << " bundleFrameId="
                    << (haveBundle ? bundle.frameId : 0u)
                    << " bundleAgeMs=" << bundleAgeMs
                    << " captureMs=" << candidateCaptureMs
                    << " commitCopyMs=" << candidateCommitCopyMs
                    << " renderMs=" << frameRenderMs
                    << " xrWaitFrameMs=" << xrWaitFrameMs
                    << " xrFrameIntervalMs=" << xrFrameIntervalMs
                    << " cadenceSerialWaitMs=" << cadenceSerialWaitMs
                    << " candidateCadenceReq=" << candidateCadenceRequestId
                    << " gamePresentToConsumeMs=" << candidateConsumeAgeMs
                    << " xrEndFrameMs=" << endFrameMs
                    << " displayPeriodMs="
                    << (static_cast<double>(fs.predictedDisplayPeriod) / 1000000.0);
                pipelineWindow.AppendAndReset(pipelineLine);
                cadence.AppendAndReset(pipelineLine);
                pipelineLine << "\n";
                const std::string line = pipelineLine.str();
                std::cout << line;
                if (pipelineLog.is_open())
                {
                    // Let the stream buffer coalesce periodic telemetry writes.
                    // Per-frame forced flushes can serialize the XR loop on disk.
                    pipelineLog << line;
                }
            }
            if (OutRunVrFileLoggingEnabled())
                timings.MaybeLog();
        }

        if (pacingLog.is_open())
        {
            pacingBuffer.Drain([&](const OutRunVR::Pacing::Sample& s) {
                pacingLog << s.xrTick << ',' << s.runGeneration << ','
                    << s.frameId << ',' << (s.cached ? 1 : 0) << ','
                    << s.gameRenderMs << ',' << s.gamePresentMs << ','
                    << s.presentToConsumeMs << ',' << s.hostCaptureMs << ','
                    << s.hostCopyMs << ',' << s.hostRenderMs << ','
                    << s.xrWaitMs << ',' << s.xrEndMs << '\n';
            });
            std::cout << "[PACING] linked XR submissions; bufferDrops="
                      << pacingBuffer.Dropped()
                      << "; no native FPS claim; HMD UNTESTED\n";
        }
        if (fieldHost && directTransportOnly)
            fieldHost.Row("direct_retirement", directRetirement.released,
                directRetirement.deferred, directRetirement.retried, directRetirement.retryMask,
                directRetirement.discarded, directRetirement.discardPending);
        OutRunVrR23VerifiedBundle::Invalidate();
        compositor.Shutdown();
        const bool clean = TeardownHostXr(d3d, viewSpace, localSpace, session, instance);
        return instanceLost || !clean ? 1 : 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << "OutRun VR host error: " << e.what() << "\n";
        OutRunVrR23VerifiedBundle::Invalidate();
        TeardownHostXr(d3d, viewSpace, localSpace, session, instance);
        return 1;
    }
}
