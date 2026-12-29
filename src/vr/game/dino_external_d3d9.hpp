#pragma once
// OutRun 2006 Dino sidecar D3D9 resources. Independent of native PMT/XPR.
// Caller supplies separately verified stereo eye world/view/projection and targets.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d9.h>
#include <algorithm>
#include <cstring>
#include <cwchar>
#include <cmath>
#include <iterator>
#include <future>
#include <new>
#include <chrono>
#include <string>
#include <vector>
#include "dino_external_sidecar.hpp"
#include "ac_runtime_diagnostics.hpp"
#include "external_car_kn5.hpp"
#include "external_car_ac_glass_face.hpp"
#include "external_car_kn5_source.hpp"
#include "external_car_kn5_skin.hpp"
#include "external_car_dds_upload.hpp"
#include "external_car_texture_alias.hpp"
#include "ac_mono_geometry_return.hpp"
#include "external_car_pbr_constants.hpp"
#include "external_car_mesh_upload.hpp"
#include "external_car_normal_repair.hpp"
#include "external_car_mesh_batch.hpp"
#include "external_car_ground.hpp"
#include "external_car_draw_order.hpp"
#include "external_car_selection.hpp"
#include "external_car_legacy_fallback.hpp"
#include "external_car_runtime_policy.hpp"
#include "dino_external_original_car_gate.hpp"
#include "dino_external_pbr_shader.hpp"
#include "external_car_pbr_stereo_scope.hpp"
#include "external_car_stereo_receipt.hpp"
#include "external_car_atomic_precommit.hpp"
#include "external_car_isolated_transaction.hpp"
#include "external_car_native_stock_replay.hpp"
#include "external_car_stereo_retry.hpp"
#include "render_semantics.hpp"
#include "../d3d9/internal_wvp_write.hpp"
#include "ac_view_policy.hpp"
#include "ac_mono_part_policy.hpp"

namespace OutRunVR::DinoSidecar {
// Independent of an optional R29 linked renderer TU: release builds can
// include the R26-safe owner instead. Check actual COM surface identities
// before any external car CPU/GPU preparation. Fail closed on any D3D error.
inline bool AcFatalDeviceResult(HRESULT h) noexcept {
    return h==D3DERR_DEVICELOST||h==D3DERR_DEVICENOTRESET||h==D3DERR_DRIVERINTERNALERROR||
        h==D3DERR_DEVICEHUNG||h==D3DERR_DEVICEREMOVED||h==D3DERR_OUTOFVIDEOMEMORY||h==E_OUTOFMEMORY;
}
inline bool MainBackbufferActive(IDirect3DDevice9* device) noexcept {
    if(!device)return false;
    IDirect3DSurface9* active=nullptr;
    IDirect3DSurface9* main=nullptr;
    const HRESULT boundHr=device->GetRenderTarget(0,&active);
    const HRESULT mainHr=device->GetBackBuffer(
        0,0,D3DBACKBUFFER_TYPE_MONO,&main);
    const bool same=SUCCEEDED(boundHr) && SUCCEEDED(mainHr) &&
        active!=nullptr && main!=nullptr && active==main;
    if(active)active->Release();
    if(main)main->Release();
    if(!same)return false;
    // R7 rejects stereo duplication when MRT1..3 is still bound even
    // with RT0 pointing at the primary backbuffer. Fail before drawing
    // any sidecar pixels rather than entering an unrecoverable mono pass.
    for(DWORD slot=1u;slot<=3u;++slot) {
        IDirect3DSurface9* auxiliary=nullptr;
        const HRESULT result=device->GetRenderTarget(slot,&auxiliary);
        const bool bound=SUCCEEDED(result) && auxiliary!=nullptr;
        if(auxiliary)auxiliary->Release();
        if(bound)return false;
        // Unsupported MRT slots or empty attachments are normal; an
        // unexpected COM failure must not certify the stereo main pass.
        if(FAILED(result) && result!=D3DERR_NOTFOUND &&
           result!=D3DERR_INVALIDCALL)
            return false;
    }
    return true;
}
// Fixed-function test must be explicitly enabled by the launch process;
// generic PBR's c0/c4/c8 matrices are not compatible with verified c64 stereo.
inline bool FixedFunctionExternalStereoProbeActive() noexcept {
    wchar_t flag[4]{};
    return GetEnvironmentVariableW(
        L"OUTRUN_VR_EXTERNAL_FIXED_FUNCTION_TEST",flag,4)==1 &&
        flag[0]==L'1' && flag[1]==L'\0';
}
// Off by default. Only the PBR diagnostic runner enables this independent
// admission route; final acceptance still requires R7's per-mesh dual-eye
// physical receipt plus its exact shader identity and restore proof.
inline bool PbrExternalStereoProbeActive() noexcept {
    wchar_t flag[4]{};
    return GetEnvironmentVariableW(
        L"OUTRUN_VR_EXTERNAL_PBR_STEREO_TEST",flag,4)==1 &&
        flag[0]==L'1' && flag[1]==L'\0';
}
// Read the launch contract once at cold selection. Missing is different
// from a supplied empty/overflowing field. The worker only sees a value copy.
template<std::size_t N>
inline const wchar_t* Kn5LaunchValue(const wchar_t* key,wchar_t (&value)[N]) noexcept {
    const auto previous=GetLastError();
    SetLastError(ERROR_SUCCESS);
    const auto n=GetEnvironmentVariableW(key,value,static_cast<DWORD>(N));
    const auto error=GetLastError();
    SetLastError(previous);
    if(!n&&error==ERROR_ENVVAR_NOT_FOUND)return nullptr;
    return n&&n<N?value:L"";
}
inline Kn5Source::Launch ReadKn5Launch(bool generic,unsigned char id) noexcept {
    wchar_t mode[2]{},slot[3]{},car[97]{},skin[97]{};
    const auto* chosenCar=Kn5LaunchValue(L"OUTRUN_VR_ASSETTO_KN5_CAR",car);
    return Kn5Source::Choose(
        Kn5LaunchValue(L"OUTRUN_VR_ASSETTO_KN5_TEST",mode),
        Kn5LaunchValue(L"OUTRUN_VR_ASSETTO_KN5_SLOT",slot),
        chosenCar,generic,id,chosenCar?Kn5LaunchValue(L"OUTRUN_VR_ASSETTO_KN5_SKIN",skin):nullptr);
}
enum class FerrariModelSlot : unsigned char { F50, Gto288, F40, GenericId };
enum class SidecarRole : unsigned char { Vehicle, DashboardOverlay };
enum class IsolatedMeshPass : unsigned char { All, OpaqueOnly, GlassOnly };
// Encoded index ranges are disjoint: body [0,MaxGroups), dashboard
// [MaxGroups,2*MaxGroups). A run owns no GPU references.
struct IsolatedGlassRun {
    const GlassDepthItem* items=nullptr;
    unsigned count=0,base=0;
};
// Created by the R7 attachment transaction while its private eye is bound.
// The raw raster callback bypasses recursive R29/R30/R33 stereo duplication.
struct IsolatedEyeRaster {
    void* context=nullptr;
    bool (*current)(void*) noexcept=nullptr;
    bool (*restoreCurrent)(void*) noexcept=nullptr;
    using MaterialCheck=bool(*)(void*) noexcept;
    HRESULT (*draw)(void*,UINT,UINT,void*,MaterialCheck) noexcept=nullptr;
    bool desktop=false; // Only the separately validated mono main-target transaction.
    unsigned privateAcEye=2u; // 0/1: explicitly admitted R7 ordered managed body; 2: never
    bool Current() const noexcept {return current&&restoreCurrent&&draw&&current(context);}
    bool Restorable() const noexcept {return restoreCurrent&&restoreCurrent(context);}
};
// Execute an independently state-restored opaque dashboard between the
// body's opaque and transparent passes, without reinitializing the body.
struct IsolatedMeshInterleave {
    void* context=nullptr;
    bool (*draw)(void*,bool&) noexcept=nullptr;
};
struct ExternalVehicleStageInput {
    // Native center matrices from the prepared player ticket. R7 derives
    // both eyes from the matching world or seated latch and the same pose FOV.
    D3DMATRIX world{},centerView{},centerProjection{};
    DashboardTelemetry dashboard{};
    FerrariModelSlot slot=FerrariModelSlot::F50;
    unsigned char carId=255;
    int acCamera=-1; // -1: original cockpit-only path; 0,1,2: pinned manager camera
    AcSceneWitness acScene{};
    bool acAlternate=false;
    std::uint64_t nativeFrame=0,pose=0;
    std::uintptr_t player=0;
    // The future body-only native owner must validate the original ticket.
    bool (*nativeCurrent)(const ExternalVehicleStageInput&) noexcept=nullptr;
    // Present can follow native frame exit. This separate predicate checks
    // the still-current native identity without requiring the callback TLS.
    bool (*publishCurrent)(const ExternalVehicleStageInput&) noexcept=nullptr;
    bool includeDashboard=false;
    // Immutable resource identities captured before native PMT omission.
    std::uint64_t bodyGeneration=0,dashboardGeneration=0;
};
// Bit positions encode fields, never addresses or filenames:
// 1 VB, 2 IB, 4 offset, 8 stride, 16 frequency 0, 32 frequency 1.
struct MonoGeometryReturn {
    const char* stage="NOT_OFFERED";
    unsigned delta=0,foreign=0;
    bool corrected=false,dormantStride=false;
    unsigned stockNull=2,returnedNull=2,stockStride=0,observedStride=0,returnedStride=0,lastStride=0;
};

struct GpuDrawResult final {
    HRESULT hr=E_FAIL;
    MeshDrawReceipt receipt{};
    const char* stage="ADMISSION";
    const char* api=nullptr;
    bool fatalDevice=false;
    HRESULT apiHr=S_OK; // only meaningful when api is non-null
    int mesh=-1,material=-1;
    unsigned skipped=0, optionalMaps=0;
    int firstSkipped=-1;
    const char* restoreStage="NOT_STARTED";
    const char* restoreBank=nullptr;
    MonoGeometryReturn monoGeometry{};
    bool isolatedEyeComplete=false; // never a live per-mesh stereo receipt
};
class GpuOwner final {
    struct CaptureDevice {
        IDirect3DDevice9* d; GpuDrawResult& log;
        HRESULT Note(const char* name,HRESULT hr) const noexcept {
            if(FAILED(hr)&&(!log.api||(!log.fatalDevice&&AcFatalDeviceResult(hr)))){log.api=name;log.apiHr=hr;}
            log.fatalDevice|=AcFatalDeviceResult(hr);
            return hr;
        }
        HRESULT GetVertexShader(IDirect3DVertexShader9** x){return Note("GetVertexShader",d->GetVertexShader(x));}
        HRESULT GetPixelShader(IDirect3DPixelShader9** x){return Note("GetPixelShader",d->GetPixelShader(x));}
        HRESULT GetVertexDeclaration(IDirect3DVertexDeclaration9** x){return Note("GetVertexDeclaration",d->GetVertexDeclaration(x));}
        HRESULT GetFVF(DWORD* x){return Note("GetFVF",d->GetFVF(x));}
        HRESULT GetVertexShaderConstantF(UINT r,float* x,UINT n){return Note("GetVertexShaderConstantF",d->GetVertexShaderConstantF(r,x,n));}
        HRESULT GetPixelShaderConstantF(UINT r,float* x,UINT n){return Note("GetPixelShaderConstantF",d->GetPixelShaderConstantF(r,x,n));}
    };
    struct GpuMesh {
        IDirect3DVertexBuffer9* vb=nullptr;
        IDirect3DIndexBuffer9* ib=nullptr;
        UINT vertexCount=0,indexCount=0;
        unsigned material=0;
        int dashboardBinding=-1;
        bool glass=false; // sorted transparent sidecar group; never occludes road depth
        float glassCenter[3]{0.f,0.f,0.f}; // local bbox centre, calculated on upload
    };
    Model cpu_{};
    ExternalTextureAliasPlan textureAliases_{};
    NormalRepairStats normalRepairStats_{};
    std::string cpuLoadFailure_{};
    const char* gpuFailure_="NONE";
    std::vector<GpuMesh> meshes_{};
    unsigned glassMeshCount_=0;
    std::vector<IDirect3DTexture9*> textures_{};
    std::vector<IDirect3DTexture9*> normals_{},orms_{};
    std::vector<bool> ormLuminance_{};
    PbrShaders pbrShaders_{};
    bool pbrReady_=false;
    IDirect3DDevice9* owner_=nullptr; // borrowed, never AddRef
    std::uint64_t gpuGeneration_=1;
    bool gpuBusy_=false;
    unsigned gpuRetirementDepth_=0;
    struct GpuOperation {
        bool& busy;
        explicit GpuOperation(bool& flag) noexcept:busy(flag){busy=true;}
        ~GpuOperation(){busy=false;}
    };
    bool loaded_=false,loadAttempted_=false;
    bool kn5Body_=false;
    Kn5Gauges::ManagerDials managerDials_{};
    struct CpuLoad {
        Model model{};
        Kn5VisualImages images{};
        Kn5Gauges::ManagerDials managerDials{};
        ExternalTextureAliasPlan textureAliases{};
        NormalRepairStats normalStats{};
        std::string error{};
        float lowest=0.f;
        bool parsed=false;
    };
    std::future<CpuLoad> cpuLoad_{};
    enum class Preparation : unsigned char {
        Cold, Reading, CpuReady, Uploading, Ready, Failed
    };
    Preparation preparation_=Preparation::Cold;
    std::size_t nextTexture_=0, nextMesh_=0, nextPbrMap_=0;
    bool pbrPrepared_=false;
    SidecarRole role_=SidecarRole::Vehicle;
    FerrariModelSlot selectedSlot_=FerrariModelSlot::F50;
    unsigned char selectedCarId_=255u;
    float modelMinLocalY_=0.f;
    bool modelBoundsReady_=false;
    // If D3D9Ex rejects an HQ allocation, do not retry multi-megabyte
    // textures on every eye Draw. Retry only after Reset/device change.
    GpuRetryPolicy gpuRetry_{};
    ExternalStereoRetryPolicy stereoRetry_{};
    ExternalIsolatedRetryPolicy isolatedRetry_{};
    std::uint64_t isolatedSeedGeneration_=0;
    // Observe the driver HRESULT at the exact stage where it failed. Do not
    // keep driver pointers or perform log I/O inside a lock/unlock pair.
    struct AllocationStatus {
        HRESULT hr=S_OK;
        const char* stage=nullptr;
        HRESULT record(HRESULT result,const char* step) noexcept {
            if(FAILED(result)){hr=result;stage=step;}
            return result;
        }
    };
    static bool ReadFile(const wchar_t* path,std::vector<std::uint8_t>& out,
                         bool strictKn5,std::size_t minimum=36u,
                         std::size_t maximum=MaxSidecarBytes,
                         std::uint64_t* observedBytes=nullptr) {
        if(observedBytes)*observedBytes=0;
        HANDLE f=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                            strictKn5?FILE_FLAG_OPEN_REPARSE_POINT:FILE_ATTRIBUTE_NORMAL,nullptr);
        if(f==INVALID_HANDLE_VALUE)return false;
        struct FileHandleGuard final {
            HANDLE handle;
            ~FileHandleGuard() noexcept {CloseHandle(handle);}
        } guard{f};
        if(strictKn5&&!Kn5Source::OpenedExpectedFile(f,path))return false;
        LARGE_INTEGER size{};
        if(!GetFileSizeEx(f,&size))return false;
        // Only trust this already verified handle. No metadata re-open,
        // additional I/O, larger allocation or change to the size limits.
        if(observedBytes&&size.QuadPart>0)*observedBytes=static_cast<std::uint64_t>(size.QuadPart);
        const bool ok=minimum<=maximum && maximum<=MaxSidecarBytes &&
                      size.QuadPart>=static_cast<LONGLONG>(minimum) &&
                      size.QuadPart<=static_cast<LONGLONG>(maximum);
        if(!ok)return false;
        if(!size.QuadPart){out.clear();return true;} // optional instrument config only
        std::vector<std::uint8_t> b(static_cast<std::size_t>(size.QuadPart));
        DWORD got=0;
        const bool read=::ReadFile(f,b.data(),static_cast<DWORD>(b.size()),&got,nullptr)!=FALSE &&
                        got==b.size();
        if(!read)return false;
        out=std::move(b);
        return true;
    }
    template<class Current>
    static bool UploadDDS(IDirect3DDevice9* dev,const Texture& texture,
                          IDirect3DTexture9** out,Current current,bool aoLuminance=false,
                          AllocationStatus* allocation=nullptr) noexcept {
        auto record=[&](HRESULT result,const char* stage){
            return allocation?allocation->record(result,stage):result;
        };
        if(!current() || !dev || !out || texture.dds.size()<128 || !texture.width ||
           !texture.height || !texture.mips)return false;
        *out=nullptr;
        if(aoLuminance&&texture.format!=TextureFormat::ARGB32)return false;
        const D3DFORMAT format=aoLuminance?D3DFMT_L8:
            texture.format==TextureFormat::DXT1?D3DFMT_DXT1:
            texture.format==TextureFormat::DXT3?D3DFMT_DXT3:
            texture.format==TextureFormat::DXT5?D3DFMT_DXT5:D3DFMT_A8R8G8B8;
        const unsigned blockBytes=texture.format==TextureFormat::DXT1?8u:
            (texture.format==TextureFormat::DXT3 || texture.format==TextureFormat::DXT5)?16u:0u;
        IDirect3DTexture9* staging=nullptr;
        if(FAILED(record(dev->CreateTexture(texture.width,texture.height,texture.mips,0,
                  format,D3DPOOL_SYSTEMMEM,&staging,nullptr),"DDS_STAGING"))||!staging||!current()) {
            if(staging)staging->Release();
            return false;
        }
        std::size_t pos=128;
        for(UINT mip=0;mip<texture.mips;++mip) {
            if(!current()){staging->Release();return false;}
            const unsigned width=(texture.width>>mip)?(texture.width>>mip):1u;
            const unsigned height=(texture.height>>mip)?(texture.height>>mip):1u;
            const unsigned rows=blockBytes?(((height+3u)/4u)?(height+3u)/4u:1u):height;
            const unsigned row=blockBytes?
                (((width+3u)/4u)?(width+3u)/4u:1u)*blockBytes:width*4u;
            if(!Bounds(pos,std::size_t(rows)*row,texture.dds.size())) {
                staging->Release();return false;
            }
            D3DLOCKED_RECT locked{};
            if(FAILED(record(staging->LockRect(mip,&locked,nullptr,0),"DDS_LOCK"))) {
                staging->Release();return false;
            }
            // A successful LockRect must be paired with exactly one unlock.
            // Failed unlock means this mip was not safely committed: never
            // allocate/publish the default-pool texture from this staging data.
            if(!CopyAndUnlockDdsMip(current()?locked.pBits:nullptr,locked.Pitch,
                    texture.dds.data()+pos,rows,row,[&]() noexcept {
                        return SUCCEEDED(record(staging->UnlockRect(mip),"DDS_UNLOCK"));
                    },aoLuminance)||!current()) {
                staging->Release();return false;
            }
            pos+=std::size_t(rows)*row;
        }
        HRESULT hr=current()?record(dev->CreateTexture(texture.width,texture.height,texture.mips,0,
            format,D3DPOOL_DEFAULT,out,nullptr),"DDS_DEFAULT"):E_FAIL;
        if(SUCCEEDED(hr) && *out&&current())hr=record(dev->UpdateTexture(staging,*out),"DDS_UPDATE");
        else hr=E_FAIL;
        staging->Release();
        if(FAILED(hr) || !*out || !current()) {
            if(*out) {(*out)->Release();*out=nullptr;}
            return false;
        }
        return true;
    }
    std::uint64_t ReleaseGpu() noexcept {
        // Detach all published ownership before calling any driver Release.
        // Nested Reset sees empty containers, not the objects being retired.
        ++gpuRetirementDepth_;
        if(++gpuGeneration_==0)++gpuGeneration_;
        const auto retiredGeneration=gpuGeneration_;
        std::vector<GpuMesh> retiredMeshes;
        std::vector<IDirect3DTexture9*> retiredTextures,retiredNormals,retiredOrms;
        retiredMeshes.swap(meshes_);
        glassMeshCount_=0;
        retiredTextures.swap(textures_);
        retiredNormals.swap(normals_);
        retiredOrms.swap(orms_);
        ormLuminance_.clear();
        pbrReady_=false;
        pbrPrepared_=false;
        nextTexture_=nextMesh_=nextPbrMap_=0;
        if(preparation_==Preparation::Uploading ||
           preparation_==Preparation::Ready)
            preparation_=loaded_?Preparation::CpuReady:Preparation::Cold;
        owner_=nullptr;
        pbrShaders_.Release();
        for(auto& mesh:retiredMeshes){
            if(mesh.vb)mesh.vb->Release();
            if(mesh.ib)mesh.ib->Release();
        }
        for(auto* texture:retiredTextures)if(texture)texture->Release();
        for(auto* texture:retiredNormals)if(texture)texture->Release();
        for(auto* texture:retiredOrms)if(texture)texture->Release();
        --gpuRetirementDepth_;
        return retiredGeneration;
    }
    bool RejectGpu(IDirect3DDevice9* device,
                   const char* reason="GPU_RESOURCE_FAILURE") noexcept {
        const auto retired=ReleaseGpu();
        if(gpuGeneration_==retired){
            gpuFailure_=reason;
            OutRunVR::AcDebug::Load("GPU_FAILED",reason);
            gpuRetry_.NoteFailure(device);
            preparation_=Preparation::Failed;
        }
        return false;
    }
    // Diagnostic A/B only: reproduce the known-working single-F50
    // fixed-function stereo route while keeping the exact same V4 OVC body,
    // transforms and normal VR runner. This deliberately ignores normal/ORM
    // maps for the current process; default production behavior stays PBR.
    static bool ForceFixedFunctionStereoProbe() noexcept {
        return FixedFunctionExternalStereoProbeActive();
    }
    // A partial draw is not recoverable by issuing the original vehicle draw
    // in the same eye: those external pixels are already on the target.
    // Stop retries until the real D3D9 Reset, preventing another partial
    // submission in subsequent frames.
    void QuarantineFailedSubmission(IDirect3DDevice9* device,const char* reason="GPU_PARTIAL_SUBMISSION") noexcept {
        const auto retired=ReleaseGpu();
        if(gpuGeneration_==retired){
            gpuRetry_.NoteFailure(device);
            gpuFailure_=reason;
            OutRunVR::AcDebug::Load("GPU_FAILED",gpuFailure_);
            preparation_=Preparation::Failed;
        }
    }
    bool BuildSidecarPath(wchar_t (&path)[MAX_PATH]) const noexcept {
        const DWORD n=GetModuleFileNameW(nullptr,path,MAX_PATH);
        if(n==0 || n>=MAX_PATH)return false;
        wchar_t* last=wcsrchr(path,L'\\');
        if(!last)return false;
        *++last=L'\0';
        // The KN5 worker receives just the game directory. Do not probe a
        // legacy body or enumerate AC folders on the native draw thread.
        if(kn5Body_)return true;
        // Explicit fixed filename allowlist. No config-controlled arbitrary
        // path, no directory scan, and no unvalidated 'install' marker.
        wchar_t genericSuffix[96]{};
        const wchar_t* suffix=nullptr;
        if(role_==SidecarRole::DashboardOverlay) {
            if(selectedCarId_>=30u)return false;
            const auto canonicalId=CanonicalFerrariExternalCarId(selectedCarId_);
            if(swprintf_s(genericSuffix,_countof(genericSuffix),
                          L"ExternalCars\\Dashboard\\car_id_%02u.ovc",
                          static_cast<unsigned>(canonicalId))<=0)
                return false;
            suffix=genericSuffix;
        } else {
            wchar_t pbrFlag[4]{};
            const bool usePbr=GetEnvironmentVariableW(
                L"OUTRUN_VR_F50_PBR_TEST",pbrFlag,4)==1 &&
                pbrFlag[0]==L'1' && pbrFlag[1]==L'\0';
            if(selectedSlot_==FerrariModelSlot::Gto288)
            suffix=L"ExternalCars\\288gto.ovc";
        else if(selectedSlot_==FerrariModelSlot::F40)
            suffix=L"ExternalCars\\f40.ovc";
            else if(selectedSlot_==FerrariModelSlot::GenericId) {
                if(selectedCarId_>=30u)return false;
                const auto canonicalId=CanonicalFerrariExternalCarId(selectedCarId_);
                if(swprintf_s(genericSuffix,_countof(genericSuffix),
                              L"ExternalCars\\car_id_%02u.ovc",
                              static_cast<unsigned>(canonicalId))<=0)
                    return false;
                suffix=genericSuffix;
                // Prefer the exact canonical per-car asset for all 16 models.
                // Legacy F50/GTO/F40 files remain a fallback only if that
                // canonical filename is genuinely absent (not malformed).
                // This path is resolved at cold load, never scanned on GPU.
                if(const wchar_t* legacy=LegacyFerrariCarSuffix(canonicalId)) {
                    wchar_t candidate[MAX_PATH]{};
                    if(std::wcslen(path)+std::wcslen(genericSuffix)+1>MAX_PATH ||
                       wcscpy_s(candidate,MAX_PATH,path)!=0 ||
                       wcscat_s(candidate,MAX_PATH,genericSuffix)!=0)
                        return false;
                    const DWORD attr=GetFileAttributesW(candidate);
                    // Do not silently replace a canonical model on access
                    // denied, network/media errors or an existing directory.
                    const DWORD error=attr==INVALID_FILE_ATTRIBUTES ?
                        GetLastError():ERROR_SUCCESS;
                    if(LegacyFallbackForMissingCanonical(
                        attr!=INVALID_FILE_ATTRIBUTES,error))
                        suffix=legacy;
                }
            } else
                suffix=ExplicitLegacyF50BodySuffix(usePbr);
        }
        if(std::wcslen(path)+std::wcslen(suffix)+1>MAX_PATH)return false;
        return wcscat_s(path,MAX_PATH,suffix)==0;
    }
    bool EnsureLoaded() {
        if(loaded_)return true;
        if(!loadAttempted_) {
            loadAttempted_=true;
            const auto launch=role_==SidecarRole::Vehicle?
                ReadKn5Launch(selectedSlot_==FerrariModelSlot::GenericId,selectedCarId_):
                Kn5Source::Launch{};
            kn5Body_=launch.kind!=Kn5Source::Kind::Ovc;
            OutRunVR::AcDebug::Load("REQUEST",SourceName());
            if(launch.kind==Kn5Source::Kind::Rejected){
                preparation_=Preparation::Failed;
                cpuLoadFailure_="KN5_MANAGER_SELECTION_INVALID";
                OutRunVR::AcDebug::Load("CPU_FAILED",cpuLoadFailure_.c_str());
                return false;
            }
            wchar_t path[MAX_PATH]{};
            if(!BuildSidecarPath(path)) {
                if(kn5Body_)cpuLoadFailure_="KN5_GAME_ROOT_INVALID";
                OutRunVR::AcDebug::Load("CPU_FAILED",kn5Body_?cpuLoadFailure_.c_str():"OVC_GAME_ROOT_INVALID");
                preparation_=Preparation::Failed;
                return false;
            }
            // Run file IO, CRC and parsing away from the native player Draw.
            // Worker accesses only local path/model values, never live game
            // state or D3D9 device resources.
            try {
            const std::wstring pathCopy(path);
            const bool batchOpaque=role_==SidecarRole::Vehicle;
            const bool kn5=kn5Body_;
            cpuLoad_=std::async(std::launch::async,[pathCopy,batchOpaque,kn5,launch]() -> CpuLoad {
                CpuLoad result{};
                try {
                    {
                        // Never retry a rejected KN5 as an OVC. Release the
                        // potentially large input before mesh postprocessing.
                        std::vector<std::uint8_t> bytes;
                        std::filesystem::path body;
                        Kn5DataFiles config;
                        const auto readAsset=[](const std::filesystem::path& path,
                                                std::size_t limit,std::vector<std::uint8_t>& data){
                            const auto source=path.wstring();
                            return ReadFile(source.c_str(),data,true,0u,limit);
                        };
                        if(kn5&&!ResolveAssettoKn5(pathCopy,body,config,result.error,readAsset,launch))
                            return result;
                        if(kn5){
                            Kn5Source::BodyFile input;
                            if(!input.Open(body)){
                                result.error="KN5_MISSING_OR_READ_FAILED";
                                return result;
                            }
                            if(launch.kind==Kn5Source::Kind::Manager){
                                Kn5Skin::Index index;
                                if(!Kn5Skin::Open(body.parent_path(),launch.skin.data(),index,result.error))
                                    return result;
                                Kn5TextureOverride override;
                                if(launch.skin[0])override=[&](std::string_view name,
                                    std::vector<std::uint8_t>& tex,std::string& error){
                                    switch(Kn5Skin::ReadOverride(index,name,readAsset,tex,error)){
                                    case Kn5Skin::Result::Found:return Kn5OverrideResult::Found;
                                    case Kn5Skin::Result::Missing:return Kn5OverrideResult::Missing;
                                    default:return Kn5OverrideResult::Rejected;
                                    }
                                };
                                result.images.decodePng=&Kn5Skin::DecodePng;
                                result.images.skinRequested=launch.skin[0]!=0;
                                if(!ParseExternalKn5Stream(input.Source(),result.model,
                                                          result.error,config,&override,&result.images,&result.managerDials))
                                    return result;
                            }else if(!ParseExternalKn5Stream(input.Source(),result.model,result.error,config))
                                return result;
                            const auto& gauges=result.model.dashboardBindings;
                            if(!result.managerDials.accepts(DashboardNeedleMask(gauges.data(),gauges.size()))){
                                result.error="KN5_GAUGE_MISSING_BINDINGS";
                                return result;
                            }
                        }else if(!ReadFile(pathCopy.c_str(),bytes,false)){
                            result.error="OVC_MISSING_OR_READ_FAILED";
                            return result;
                        }else if(!Parse(bytes.data(),bytes.size(),result.model,result.error))
                            return result;
                    }
                    result.normalStats=RepairExternalModelNormals(result.model);
                    result.textureAliases=BuildExternalTextureAliasPlan(result.model);
                    for(auto& mat:result.model.pbrMaterials){
                        const auto& map=mat.orm;
                        mat.ormAoOnly=map.format==TextureFormat::ARGB32&&map.dds.size()>128u&&
                            IsAoOnlyBgraPixels(map.dds.data()+128u,map.dds.size()-128u);
                    }
                    if(batchOpaque)BatchExternalOpaqueMeshes(result.model);
                    DeduplicateExternalVertices(result.model);
                    // Narrow only after exact dedup has proved the new
                    // vertex range. Newly compatible adjacent meshes can
                    // merge without any extra runtime draw or 32-bit upload.
                    if(NarrowExternalIndexBuffers(result.model)&&batchOpaque&&
                        BatchExternalOpaqueMeshes(result.model))
                        DeduplicateExternalVertices(result.model);
                    float lowest=10000.f;
                    for(const auto& mesh:result.model.meshes) {
                        IndexedMeshBounds bounds{};
                        if(!ComputeIndexedMeshBounds(mesh,bounds)) {
                            result.error=kn5?"KN5_INVALID_INDEXED_BOUNDS":"OVC_INVALID_INDEXED_BOUNDS";
                            return result;
                        }
                        lowest=(std::min)(lowest,bounds.low[1]);
                    }
                    result.lowest=lowest;
                    result.parsed=true;
                } catch(...) {
                    result.parsed=false;
                    result.error=kn5?"KN5_PARSE_EXCEPTION":"OVC_PARSE_EXCEPTION";
                }
                return result;
            });
            preparation_=Preparation::Reading;
            OutRunVR::AcDebug::Load("CPU_READING",SourceName());
            }catch(...){
                // Thread/resource exhaustion must become a visible stock
                // fallback, not a permanently attempted but COLD selection.
                preparation_=Preparation::Failed;
                cpuLoadFailure_=kn5Body_?"KN5_CPU_WORKER_START_FAILED":"OVC_CPU_WORKER_START_FAILED";
                OutRunVR::AcDebug::Load("CPU_FAILED",cpuLoadFailure_.c_str());
            }
            return false;
        }
        if(!cpuLoad_.valid())return false;
        if(cpuLoad_.wait_for(std::chrono::seconds(0)) !=
           std::future_status::ready)
            return false;
        CpuLoad result=cpuLoad_.get();
        if(!result.parsed) {
            cpuLoadFailure_=std::move(result.error);
            if(cpuLoadFailure_.empty())cpuLoadFailure_=kn5Body_?"KN5_PARSE_UNKNOWN":"OVC_PARSE_UNKNOWN";
            OutRunVR::AcDebug::Load("CPU_FAILED",cpuLoadFailure_.c_str());
            preparation_=Preparation::Failed;
            return false;
        }
        if(role_==SidecarRole::Vehicle) {
            float validatedLift=0.f;
            if(!ComputeExternalFloorLift(0.22f,result.lowest,validatedLift)) {
                cpuLoadFailure_=kn5Body_?"KN5_INVALID_FLOOR_ENVELOPE":"OVC_INVALID_FLOOR_ENVELOPE";
                OutRunVR::AcDebug::Load("CPU_FAILED",cpuLoadFailure_.c_str());
                preparation_=Preparation::Failed;
                return false;
            }
        } else if(!std::isfinite(result.lowest) ||
                  result.lowest < -10.f || result.lowest > 10.f) {
            cpuLoadFailure_="OVC_INVALID_DASHBOARD_ENVELOPE";
            OutRunVR::AcDebug::Load("CPU_FAILED",cpuLoadFailure_.c_str());
            preparation_=Preparation::Failed;
            return false;
        }
        modelMinLocalY_=result.lowest;
        modelBoundsReady_=true;
        cpu_=std::move(result.model);
        managerDials_=result.managerDials;
        textureAliases_=std::move(result.textureAliases);
        cpuLoadFailure_.clear();
        normalRepairStats_=result.normalStats;
        loaded_=true;
        preparation_=Preparation::CpuReady;
        if(cpu_.acVisual){
            const auto mask=managerDials_.staticMask;
            if(mask)OutRunVR::AcDebug::Load(mask==DashboardBothNeedles?"GAUGE_STATIC_BOTH":
                mask==DashboardSpeedNeedleBit?"GAUGE_STATIC_SPEED":"GAUGE_STATIC_RPM","KN5_GAUGE_CURVE");
            for(unsigned dial=0;dial<2;++dial){
                const auto& note=managerDials_.notes[dial];
                if(note[0])OutRunVR::AcDebug::Load(dial?"GAUGE_RPM":"GAUGE_SPEED",note.data());
            }
            const auto& gear=managerDials_.gear;
            if(gear.report()){
                char detail[64]{};
                std::snprintf(detail,sizeof(detail),"KN5_GEAR_VECTOR_P%u_C%u",gear.position,gear.color);
                OutRunVR::AcDebug::Load(gear.omitted?"GEAR_OMITTED":"GEAR_VEC3",detail);
            }
            const auto& info=result.images;
            OutRunVR::AcDebug::Images(info.skinRequested,info.references,info.skinMatches,info.embeddedPng);
        }
        OutRunVR::AcDebug::Load("CPU_READY",SourceName());
        return true;
    }
    bool EnsureGpu(IDirect3DDevice9* dev) {
        if(!dev || !EnsureLoaded())return false;
        if(!gpuRetry_.CanAttempt(dev))return false;
        if(owner_==dev && preparation_==Preparation::Ready)return true;
        if(owner_!=dev) {
            const auto retired=ReleaseGpu();
            if(gpuGeneration_!=retired)return false;
            owner_=dev;
            // Preallocate before any COM allocation: no failure may strand a
            // GPU mesh outside the owned vector.
            meshes_.reserve(cpu_.meshes.size());
            textures_.resize(cpu_.textures.size(),nullptr);
            preparation_=Preparation::Uploading;
            OutRunVR::AcDebug::Load("GPU_UPLOADING",SourceName());
        }
        const auto generation=gpuGeneration_;
        const auto current=[&](){return gpuGeneration_==generation&&owner_==dev&&!gpuRetirementDepth_;};
        const auto reject=[&](const char* reason){return current()?RejectGpu(dev,reason):false;};
        AllocationStatus allocation{};
        const auto rejectResource=[&](const char* fallback){
            if(!current())return false;
            if(kn5Body_&&(allocation.hr==E_OUTOFMEMORY||allocation.hr==D3DERR_OUTOFVIDEOMEMORY)){
                const char* reason=allocation.hr==D3DERR_OUTOFVIDEOMEMORY?
                    "KN5_D3D9_OUT_OF_VIDEO_MEMORY":"KN5_D3D9_OUT_OF_MEMORY";
                OutRunVR::AcDebug::Fallback(reason,allocation.stage,SourceName(),selectedCarId_);
                return reject(reason);
            }
            return reject(fallback);
        };
        const bool fixedFunctionStereoProbe=ForceFixedFunctionStereoProbe();
        // Start the shared CPU compile in parallel with incremental texture
        // upload. Pending bytecode is not a GPU failure or a reset request.
        if(cpu_.acVisual && fixedFunctionStereoProbe)return reject("KN5_VISUAL_REQUIRES_SHADER_ROUTE");
        if((cpu_.acVisual||cpu_.pbrEnabled)&&!fixedFunctionStereoProbe)
            PbrShaders::Prewarm(cpu_.acVisual);
        // The original car stays active until the LAST upload succeeds.
        // Keep each frame's preparation to one DDS or one mesh allocation.
        while(nextTexture_<cpu_.textures.size()) {
            const auto material=nextTexture_;
            if(textureAliases_.albedo[material]!=material){
                if(!ResolveExternalTexture(textures_,textureAliases_.albedo,
                    static_cast<unsigned>(material)))return reject("ALBEDO_ALIAS_OWNER_MISSING");
                ++nextTexture_;continue;
            }
            IDirect3DTexture9* pending=nullptr;
            if(!UploadDDS(dev,cpu_.textures[material],&pending,current,false,&allocation))
                return rejectResource("ALBEDO_DDS_UPLOAD_FAILED");
            PublishExternalGpuResource(pending,current,[&](auto* texture){
                textures_[material]=texture;++nextTexture_;
            });
            return false;
        }
        // An opted-in PBR car stays stock until its maps and shaders are ready.
        // Never silently fall back to unlit textures for a failed PBR upload.
        if(!pbrPrepared_ && cpu_.pbrEnabled && !fixedFunctionStereoProbe) {
            const auto count=cpu_.pbrMaterials.size();
            if(normals_.size()!=count)normals_.resize(count,nullptr);
            if(orms_.size()!=count)orms_.resize(count,nullptr);
            if(ormLuminance_.size()!=count)ormLuminance_.resize(count,false);
            // Only one actual PBR map upload per player callback.
            while(nextPbrMap_<count*2u) {
                const std::size_t index=nextPbrMap_;
                const auto material=index/2u;
                const bool normal=(index%2u)==0u;
                const auto& src=normal ? cpu_.pbrMaterials[material].normal
                                       : cpu_.pbrMaterials[material].orm;
                if(src.dds.empty()){++nextPbrMap_;continue;}
                const auto& aliases=normal?textureAliases_.normal:textureAliases_.orm;
                const auto& resources=normal?normals_:orms_;
                if(aliases[material]!=material){
                    if(!ResolveExternalTexture(resources,aliases,
                        static_cast<unsigned>(material)))return reject("PBR_ALIAS_OWNER_MISSING");
                    ++nextPbrMap_;continue;
                }
                IDirect3DTexture9* pending=nullptr;
                // Optional L8; preserve exact RGBA if the driver rejects it.
                bool compact=!normal&&cpu_.pbrMaterials[material].ormAoOnly;
                if(compact&&!UploadDDS(dev,src,&pending,current,true))compact=false;
                if(!compact&&(!current()||!UploadDDS(dev,src,&pending,current)))
                    return reject(normal?"NORMAL_DDS_UPLOAD_FAILED":"ORM_DDS_UPLOAD_FAILED");
                PublishExternalGpuResource(pending,current,[&](auto* texture){
                    (normal?normals_[material]:orms_[material])=texture;
                    if(!normal)ormLuminance_[material]=compact;
                    ++nextPbrMap_;
                });
                return false;
            }
            // Bind only after every normal/ORM allocation succeeded.
            const auto shaderReady=pbrShaders_.Ensure(dev);
            if(!current()||shaderReady==PbrShaders::Preparation::Pending)return false;
            pbrReady_=shaderReady==PbrShaders::Preparation::Ready;
            if(!pbrReady_)return reject("PBR_SHADER_UNAVAILABLE");
        }
        if(cpu_.acVisual&&!pbrPrepared_){
            const auto shaderReady=pbrShaders_.Ensure(dev,true);
            if(!current()||shaderReady==PbrShaders::Preparation::Pending)return false;
            pbrReady_=shaderReady==PbrShaders::Preparation::Ready;
            if(!pbrReady_)return reject("KN5_AC_SHADER_UNAVAILABLE");
        }
        pbrPrepared_=true;
        if(nextMesh_<cpu_.meshes.size()) {
            const auto meshIndex=nextMesh_;
            const auto& m=cpu_.meshes[meshIndex];
            GpuMesh next{};
            next.material=m.material;
            for(std::size_t binding=0;binding<cpu_.dashboardBindings.size();++binding)
                if(cpu_.dashboardBindings[binding].meshIndex==meshIndex) {
                    next.dashboardBinding=static_cast<int>(binding);
                    break;
                }
            next.glass=IsExternalGlassMesh(m);
            if(next.glass) {
                IndexedMeshBounds bounds{};
                if(!ComputeIndexedMeshBounds(m,bounds))
                    return reject("GLASS_INDEXED_BOUNDS_INVALID");
                for(unsigned k=0;k<3;++k)
                    next.glassCenter[k]=bounds.low[k]*0.5f+bounds.high[k]*0.5f;
            }
            next.vertexCount=static_cast<UINT>(m.vertices.size());
            next.indexCount=static_cast<UINT>(m.indices.size());
            const UINT vertexBytes=next.vertexCount*sizeof(Vertex);
            const UINT indexBytes=next.indexCount*(m.index32?4u:2u);
            if(!current()||FAILED(allocation.record(dev->CreateVertexBuffer(vertexBytes,D3DUSAGE_WRITEONLY,
                    D3DFVF_XYZ|D3DFVF_NORMAL|D3DFVF_TEX1,D3DPOOL_DEFAULT,&next.vb,nullptr),
                    "MESH_VERTEX")) || !next.vb || !current() ||
               FAILED(allocation.record(dev->CreateIndexBuffer(indexBytes,D3DUSAGE_WRITEONLY,
                    m.index32?D3DFMT_INDEX32:D3DFMT_INDEX16,
                    D3DPOOL_DEFAULT,&next.ib,nullptr),"MESH_INDEX")) || !next.ib || !current()) {
                if(next.vb)next.vb->Release();
                if(next.ib)next.ib->Release();
                return rejectResource("GPU_MESH_ALLOCATION_FAILED");
            }
            if(!UploadExternalMeshBuffer(
                    [&](void** data) noexcept {
                        return SUCCEEDED(allocation.record(next.vb->Lock(0,vertexBytes,data,0),"VERTEX_LOCK"));
                    },
                    [&](void* data) noexcept {
                        std::memcpy(data,m.vertices.data(),vertexBytes);
                    },
                    [&]() noexcept {return SUCCEEDED(allocation.record(next.vb->Unlock(),"VERTEX_UNLOCK"));},current)) {
                next.vb->Release();next.ib->Release();
                return rejectResource("VERTEX_BUFFER_UPLOAD_FAILED");
            }
            if(!UploadExternalMeshBuffer(
                    [&](void** data) noexcept {
                        return SUCCEEDED(allocation.record(next.ib->Lock(0,indexBytes,data,0),"INDEX_LOCK"));
                    },
                    [&](void* data) noexcept {
                        if(m.index32)
                            std::memcpy(data,m.indices.data(),indexBytes);
                        else {
                            // OVC1/16-bit OVC2 require explicit narrowing.
                            auto* indexOut=static_cast<std::uint16_t*>(data);
                            for(UINT i=0;i<next.indexCount;++i)
                                indexOut[i]=static_cast<std::uint16_t>(m.indices[i]);
                        }
                    },
                    [&]() noexcept {return SUCCEEDED(allocation.record(next.ib->Unlock(),"INDEX_UNLOCK"));},current)) {
                next.vb->Release();next.ib->Release();
                return rejectResource("INDEX_BUFFER_UPLOAD_FAILED");
            }
            // Both buffers are local and their final Unlock was fenced.
            // No driver call occurs before this owner-local publication.
            meshes_.push_back(next);
            if(next.glass)++glassMeshCount_;
            ++nextMesh_;
            return false;
        }
        if(!current())return false;
        preparation_=Preparation::Ready;
        OutRunVR::AcDebug::Load("GPU_READY",MaterialModeName());
        return true;
    }
    const DashboardBinding* DashboardFor(const GpuMesh& mesh) const noexcept {
        if(mesh.dashboardBinding<0 ||
           static_cast<std::size_t>(mesh.dashboardBinding)>=cpu_.dashboardBindings.size())
            return nullptr;
        return &cpu_.dashboardBindings[static_cast<std::size_t>(mesh.dashboardBinding)];
    }
    static D3DMATRIX AnimatedWorld(const D3DMATRIX& base,
                                   const DashboardBinding* binding,
                                   const DashboardTelemetry& telemetry) noexcept {
        DashboardMatrix input{};
        std::memcpy(input.data(),&base.m[0][0],sizeof(D3DMATRIX));
        const DashboardMatrix animated=
            DashboardWorldMatrix(input,binding,telemetry);
        D3DMATRIX out{};
        std::memcpy(&out.m[0][0],animated.data(),sizeof(D3DMATRIX));
        return out;
    }
public:
    explicit GpuOwner(SidecarRole role=SidecarRole::Vehicle) noexcept:role_(role){}
    ~GpuOwner(){ReleaseGpu();}
    GpuOwner(const GpuOwner&)=delete;
    GpuOwner& operator=(const GpuOwner&)=delete;
    // Called only from the validated native player callback. One fixed slot
    // is loaded per race; never accept paths from settings or user input.
    // Only the dedicated AC probe selects KN5 instead of the normal OVC.
    bool SelectSidecar(FerrariModelSlot next,
                       unsigned char carId=255u) noexcept {
        const unsigned char nextCarId=
            next==FerrariModelSlot::GenericId && carId<30u ?
                CanonicalFerrariExternalCarId(carId):carId;
        // A tuned/non-tuned transition must share one validated CPU and GPU
        // resource identity, avoiding repeated large DDS uploads per slot.
        if(next==FerrariModelSlot::GenericId && nextCarId>=30u)
            return false;
        if(next==selectedSlot_ && nextCarId==selectedCarId_)return false;
        if(gpuBusy_||gpuRetirementDepth_)return false;
        GpuOperation operation(gpuBusy_);
        // No blocking wait on the player callback: a large old OVC parse
        // must finish asynchronously while native PMT is still displayed.
        // Re-attempt the pending selection on the next native callback.
        if(cpuLoad_.valid() &&
           cpuLoad_.wait_for(std::chrono::seconds(0)) !=
               std::future_status::ready)
            return false;
        // A ready future is safe to destroy without waiting; do not let a
        // stale old-car payload migrate to the new selection.
        cpuLoad_=std::future<CpuLoad>{};
        const auto retired=ReleaseGpu();
        if(gpuGeneration_!=retired)return false;
        cpu_=Model{};
        managerDials_={};
        textureAliases_={};
        normalRepairStats_={};
        cpuLoadFailure_.clear();
        gpuFailure_="NONE";
        loaded_=false;
        kn5Body_=false;
        preparation_=Preparation::Cold;
        loadAttempted_=false;
        gpuRetry_.OnReset();
        stereoRetry_.OnSelectionOrDeviceReset();
        isolatedRetry_.Reset();
        selectedSlot_=next;
        selectedCarId_=nextCarId;
        modelBoundsReady_=false;
        modelMinLocalY_=0.f;
        return true;
    }
    bool SelectionMatches(FerrariModelSlot requested,
                          unsigned char carId=255u) const noexcept {
        const unsigned char canonical =
            requested==FerrariModelSlot::GenericId && carId<30u
            ? CanonicalFerrariExternalCarId(carId):carId;
        return selectedSlot_==requested && selectedCarId_==canonical;
    }
    void OnDeviceReset() noexcept {
        ReleaseGpu();
        gpuRetry_.OnReset();
        stereoRetry_.OnSelectionOrDeviceReset();
        isolatedRetry_.Reset();
        // A missing/corrupt sidecar is not retried on every eye draw.
        // Re-arm only after a real device reset or race->menu boundary so a
        // corrected OVC can be picked up next race without restarting the EXE.
        // Preserve a successfully parsed CPU model across device-loss resets
        // to avoid re-reading 100+ MiB of DDS from disk during gameplay.
        if(loaded_)preparation_=Preparation::CpuReady;
        if(!loaded_ && !cpuLoad_.valid()) {
            loadAttempted_=false;
            preparation_=Preparation::Cold;
        }
    }
    // A verified-epoch mismatch after GPU submissions is not recoverable
    // by drawing the stock body over the already modified eye. Keep the
    // current frame partial and use original PMT from the next frame.
    void QuarantineUnsafeFrame(IDirect3DDevice9* device,const char* reason="GPU_PARTIAL_SUBMISSION") noexcept {
        QuarantineFailedSubmission(device,reason);
    }
    bool UsesKn5Cockpit() const noexcept {return kn5Body_;}
    // Both authored dials remain required. Only the managed visual loader
    // may admit a verified static needle instead of live animation. No
    // synthetic coverage, telemetry bypass or legacy dashboard overlay.
    bool Kn5DashboardReady(const DashboardTelemetry& sample) const noexcept {
        return kn5Body_&&loaded_&&sample.valid&&sample.gear<=7u&&
            std::isfinite(sample.speedKph)&&std::isfinite(sample.rpm)&&
            (cpu_.acVisual||!managerDials_.staticMask)&&managerDials_.accepts(DashboardNeedleCoverage());
    }
    const char* SourceName() const noexcept {
        return kn5Body_?"KN5":"OVC";
    }
    const char* LastLoadFailureName() const noexcept {
        if(gpuFailure_ && std::strcmp(gpuFailure_,"NONE")!=0)return gpuFailure_;
        return cpuLoadFailure_.empty() ? "NONE" : cpuLoadFailure_.c_str();
    }
    const char* PreparationName() const noexcept {
        switch(preparation_) {
        case Preparation::Cold:return "COLD";
        case Preparation::Reading:return "CPU_READING";
        case Preparation::CpuReady:return "CPU_READY";
        case Preparation::Uploading:return "GPU_UPLOADING";
        case Preparation::Ready:return "GPU_READY";
        default:return "FAILED";
        }
    }
    // A validated PBR-format OVC does not imply PBR is actually drawn:
    // strict native per-eye fixed-function testing deliberately bypasses
    // normal/ORM uploads and the unverified c0/c4/c8 vertex shader.
    const char* MaterialModeName() const noexcept {
        if(preparation_!=Preparation::Ready)return "NOT_READY";
        if(pbrReady_)return cpu_.acVisual?"KN5_AC_MATERIAL_SHADER":"PBR_SHADER";
        return cpu_.pbrEnabled ?
            "FIXED_FN_ALBEDO_ONLY_PBR_MAPS_BYPASSED" :
            "FIXED_FN_ALBEDO_ONLY";
    }
    NormalRepairStats NormalRecovery() const noexcept {return normalRepairStats_;}
    unsigned CountAcMaterialTextures(unsigned AcMaterial::Material::*slot,bool uploaded) const noexcept {
        if(!cpu_.acVisual||(uploaded&&!pbrReady_))return 0;
        std::array<bool,Kn5MaxTextures> seen{};
        unsigned count=0;
        for(const auto& material:cpu_.acMaterials){
            const auto id=material.*slot;
            if(id>=cpu_.textures.size()||id>=seen.size())continue;
            if(uploaded&&!ResolveExternalTexture(textures_,textureAliases_.albedo,id))continue;
            const auto key=uploaded?textureAliases_.albedo[id]:id;
            if(key<seen.size()&&!seen[key]){seen[key]=true;++count;}
        }
        return count;
    }
    unsigned AcReflectionMasksOnGpu() const noexcept {
        return CountAcMaterialTextures(&AcMaterial::Material::maps,true);
    }
    unsigned AcSkippedShiftParts() const noexcept { return cpu_.acSkippedShiftParts; }
    unsigned AcDetailMapsOnGpu() const noexcept {
        return CountAcMaterialTextures(&AcMaterial::Material::detail,true);
    }
    unsigned NormalMapsInAsset() const noexcept {
        if(cpu_.acVisual)return CountAcMaterialTextures(&AcMaterial::Material::normal,false);
        unsigned count=0;
        for(const auto& p:cpu_.pbrMaterials)
            if(!p.normal.dds.empty())++count;
        return count;
    }
    unsigned OrmMapsInAsset() const noexcept {
        unsigned count=0;
        for(const auto& p:cpu_.pbrMaterials)
            if(!p.orm.dds.empty())++count;
        return count;
    }
    unsigned NormalMapsOnGpu() const noexcept {
        if(cpu_.acVisual)return CountAcMaterialTextures(&AcMaterial::Material::normal,true);
        if(!pbrReady_)return 0;
        unsigned count=0;
        for(unsigned i=0;i<textureAliases_.normal.size();++i)
            if(ResolveExternalTexture(normals_,textureAliases_.normal,i))++count;
        return count;
    }
    unsigned OrmMapsOnGpu() const noexcept {
        if(!pbrReady_)return 0;
        unsigned count=0;
        for(unsigned i=0;i<textureAliases_.orm.size();++i)
            if(ResolveExternalTexture(orms_,textureAliases_.orm,i))++count;
        return count;
    }
    bool Loaded() const noexcept {return loaded_;}
    bool ReadyForCandidateSeed(IDirect3DDevice9* device,FerrariModelSlot slot,
                               unsigned char carId) const noexcept {
        return device&&owner_==device&&loaded_&&preparation_==Preparation::Ready&&
            !gpuBusy_&&!gpuRetirementDepth_&&SelectionMatches(slot,carId);
    }
    // A GAME -> GOAL scene cut is not a device loss. Only a previously
    // admitted, healthy manager body can keep its immutable GPU bytes.
    // Retire the old generation even then: a fresh seed is still mandatory.
    std::uint64_t ManagedGoalGeneration(IDirect3DDevice9* device,int selected,
                                        std::uint64_t previous,bool returningToRace) noexcept {
        if(role_!=SidecarRole::Vehicle||!kn5Body_||!cpu_.acVisual||!pbrReady_||!glassMeshCount_||
           selected<0||selected>=30||!IsFerrari16CanonicalCarId(static_cast<unsigned char>(selected))||
           !ReadyForCandidateSeed(device,FerrariModelSlot::GenericId,static_cast<unsigned char>(selected)))
            return 0;
        if(previous){
            if(previous!=gpuGeneration_)return 0;
            if(!returningToRace)return previous; // still in the same GOAL
        }else if(!IsolatedCandidateSeedAdmitted(isolatedRetry_.epoch))return 0; // gameplay only
        if(++gpuGeneration_==0)++gpuGeneration_;
        isolatedSeedGeneration_=0; // keep any existing failure cooldown
        return gpuGeneration_;
    }
    // Only the full-scene seed owner consumes a frame. DrawNativeScene
    // never decrements this budget on either private eye.
    bool AllowIsolatedCandidateSeed(std::uint64_t epoch,bool preview=false) noexcept {
        const bool allowed=isolatedRetry_.AllowSeed(epoch,preview);
        isolatedSeedGeneration_=allowed?gpuGeneration_:0;
        return allowed;
    }
    bool IsolatedCandidateSeedAdmitted(std::uint64_t epoch,bool preview=false) const noexcept {
        return isolatedSeedGeneration_==gpuGeneration_&&isolatedRetry_.Admitted(epoch,preview);
    }
    std::uint64_t CandidateResourceGeneration(IDirect3DDevice9* device,
            FerrariModelSlot slot,unsigned char carId) const noexcept {
        return ReadyForCandidateSeed(device,slot,carId)?gpuGeneration_:0;
    }
    // gpuBusy_ is expected while this private eye owns the GPU operation.
    // Retirement, selection and device identity must still match.
    bool CandidateResourceCurrent(IDirect3DDevice9* device,FerrariModelSlot slot,
            unsigned char carId,std::uint64_t generation,std::uint64_t epoch,bool preview=false) const noexcept {
        return generation&&generation==gpuGeneration_&&device&&owner_==device&&
            loaded_&&preparation_==Preparation::Ready&&!gpuRetirementDepth_&&
            SelectionMatches(slot,carId)&&IsolatedCandidateSeedAdmitted(epoch,preview);
    }
    bool HasGlassMeshes() const noexcept {return glassMeshCount_!=0;}
    // API name retained for the existing large game-hook call site: return
    // individual bit coverage (1=speed, 2=RPM), NOT a boolean pair flag.
    unsigned HasEmbeddedSpeedAndRpm() const noexcept {
        return role_==SidecarRole::Vehicle && loaded_ ?
            DashboardNeedleMask(cpu_.dashboardBindings.data(),
                                cpu_.dashboardBindings.size()) : 0u;
    }
    unsigned DashboardNeedleCoverage() const noexcept {
        return loaded_?DashboardNeedleMask(cpu_.dashboardBindings.data(),
            cpu_.dashboardBindings.size()):0u;
    }
    unsigned DashboardGearCoverage() const noexcept {
        return loaded_?DashboardGearMask(cpu_.dashboardBindings.data(),
            cpu_.dashboardBindings.size()):0u;
    }
    // Only body-owned gear bindings can suppress a matching overlay gear.
    unsigned EmbeddedGearMask() const noexcept {
        return role_==SidecarRole::Vehicle && loaded_ ?
            DashboardGearMask(cpu_.dashboardBindings.data(),
                              cpu_.dashboardBindings.size()) : 0u;
    }
    // Only a real installed sidecar with a resolvable fixed filename may
    // become a render candidate. Parse/CRC/PBR/ground QA still guard draw.
    bool Installed() const noexcept {
        // The worker, not a directory attribute, validates KN5 availability.
        if(kn5Body_)return loaded_;
        wchar_t path[MAX_PATH]{};
        if(!BuildSidecarPath(path))return false;
        const DWORD flags=GetFileAttributesW(path);
        return flags!=INVALID_FILE_ATTRIBUTES &&
            (flags&FILE_ATTRIBUTE_DIRECTORY)==0;
    }
    bool SafeFloorLift(float requested,float& effective) noexcept {
        try {
            // EnsureLoaded already opens, bounds-checks and CRC-verifies the
            // fixed path exactly once per selected canonical car. Repeating
            // GetFileAttributesW per-eye/per-frame is unnecessary disk work.
            if(role_!=SidecarRole::Vehicle ||
               !EnsureLoaded() || !modelBoundsReady_)
                return false;
            return ComputeExternalFloorLift(
                requested,modelMinLocalY_,effective);
        } catch(...) {
            return false; // never crash native player callback
        }
    }
    bool EnsureResources(IDirect3DDevice9* device) noexcept {
        if(gpuBusy_||gpuRetirementDepth_)return false;
        GpuOperation operation(gpuBusy_);
        try{return EnsureGpu(device);}catch(const std::bad_alloc&){
            return owner_==device&&device?RejectGpu(device,
                kn5Body_?"KN5_D3D9_OUT_OF_MEMORY":"GPU_RESOURCE_FAILURE"):false;
        }catch(...){
            return owner_==device&&device?RejectGpu(device):false;
        }
    }
    bool PrepareManagedMono(IDirect3DDevice9* device,unsigned char id,float& lift) noexcept {
        return device&&SelectionMatches(FerrariModelSlot::GenericId,id)&&
            // SafeFloorLift drives asynchronous cold selection. The KN5 source
            // flag is initially false; reading it first permanently blocks I/O.
            SafeFloorLift(0.f,lift)&&UsesKn5Cockpit()&&EnsureResources(device);
    }
    // Call exactly once from the verified original player world-render scope.
    // The existing Quest/R26 D3D9 renderer remains the sole stereo owner and
    // duplicates these fixed-function DrawIndexedPrimitive calls per eye.
    // Collect only the visible transparent meshes using the same animated
    // transform as the physical DIP. This is CPU-only and does not consume
    // a retry token or touch a D3D state block. R7 pins both GPU generations.
    bool CollectIsolatedGlass(const D3DMATRIX& world,const D3DMATRIX& view,
        const D3DMATRIX& projection,const DashboardTelemetry& dashboard,
        unsigned embeddedNeedleMask,unsigned embeddedGearMask,
        GlassDepthItem* output,unsigned capacity,unsigned& count) const noexcept {
        if(!output||count>capacity||gpuBusy_||gpuRetirementDepth_||
            preparation_!=Preparation::Ready||meshes_.size()>MaxGroups)return false;
        const unsigned base=role_==SidecarRole::DashboardOverlay?MaxGroups:0u;
        for(unsigned i=0;i<meshes_.size();++i){
            const auto& m=meshes_[i];
            if(!m.glass)continue;
            const auto* binding=DashboardFor(m);
            if(!DashboardOverlayMeshVisible(binding,dashboard,embeddedNeedleMask,embeddedGearMask))continue;
            // Reject a broken visible glass group before either private
            // eye, and before the ordered stock omission window opens.
            if(count==capacity||!m.vb||!m.ib||!m.vertexCount||!m.indexCount||
                m.indexCount%3u||m.material>=(cpu_.acVisual?cpu_.acMaterials.size():MaxMaterials))return false;
            const D3DMATRIX meshWorld=AnimatedWorld(world,binding,dashboard);
            output[count++]={base+i,ExternalGlassViewDepth(m.glassCenter,
                &meshWorld.m[0][0],&view.m[0][0],projection._34)};
        }
        return true;
    }
    GpuDrawResult DrawNativeScene(IDirect3DDevice9* device,
                    const D3DMATRIX& world,const D3DMATRIX& view,
                    const D3DMATRIX& projection,
                    const DashboardTelemetry& dashboard,
                     unsigned embeddedNeedleMask=0u,
                     std::uint64_t expectedNativeFrame=0,
                     std::uint64_t expectedPose=0,
                     unsigned embeddedGearMask=0u,
                     const IsolatedEyeRaster* isolated=nullptr,
                     IsolatedMeshPass phase=IsolatedMeshPass::All,
                     const IsolatedMeshInterleave* between=nullptr,
                     const IsolatedGlassRun* glassRun=nullptr) noexcept {
        GpuDrawResult result{};
        const auto originalWriter=OutRunVR::InternalWvp::Serial();
        auto writerCurrent=[&](){return !isolated||originalWriter==OutRunVR::InternalWvp::Serial();};
        if(gpuBusy_||gpuRetirementDepth_)return result;
        if(glassRun&&(!isolated||between||phase!=IsolatedMeshPass::GlassOnly||
            !glassRun->items||!glassRun->count||glassRun->count>MaxGroups))return result;
        if(between&&(!isolated||!between->draw||phase!=IsolatedMeshPass::All||
            role_!=SidecarRole::Vehicle))return result;
        // First-party safety gate, independent of whether R7/R30/R33
        // vtable hooks installed successfully. No whole-vehicle isolated
        // L/R color+depth stage and pair-atomic publication exists yet.
        // Return BEFORE D3D state setup, resource creation or any DIP so
        // the original 49F3E0 player callback remains the sole raster owner.
        if(!isolated){if(phase!=IsolatedMeshPass::All||!RuntimeExternalCarAtomicStageReady())return result;}
        else if(!isolated->Current())return result;
        // A stale/invalid ticket must not consume retry budget or start
        // any expensive DDS/mesh preparation.
        const bool mono=isolated&&isolated->desktop;
        if(!device||!expectedNativeFrame||(mono?(expectedPose||phase!=IsolatedMeshPass::All||
            !UsesKn5Cockpit()||role_!=SidecarRole::Vehicle):!expectedPose))return result;
        if(!isolated) {
            if(!stereoRetry_.AllowNativeAttempt())return result;
            if(!EnsureResources(device))return result;
        } else if(owner_!=device||preparation_!=Preparation::Ready||!isolated->Current()||!writerCurrent())return result;
        GpuOperation operation(gpuBusy_);
        const auto generation=gpuGeneration_;
        auto owned=[&](){return gpuGeneration_==generation&&owner_==device&&!gpuRetirementDepth_;};
        // Raster admission and restoration are separate permissions. Once
        // either isolated permission is observed lost, a later callback
        // returning true cannot resurrect that permission in this eye.
        bool rasterLost=false,restoreLost=false;
        auto current=[&](){
            const bool ok=!rasterLost&&owned()&&writerCurrent()&&(!isolated||isolated->Current())&&owned()&&writerCurrent();
            if(isolated&&!ok)rasterLost=true;
            return ok;
        };
        auto restorable=[&](){
            const bool ok=!restoreLost&&owned()&&(!isolated||isolated->Restorable())&&owned();
            if(isolated&&!ok)restoreLost=true;
            return ok;
        };
        // Freeze the eligible mesh indices before any state-block/driver
        // work. The isolated owner is immutable for this GPU generation.
        // Opaque order stays source order; only visible glass is depth sorted.
        // Do not invoke native-current callbacks for skipped meshes in either
        // pass. Keep legacy live-DIP iteration and admission unchanged.
        std::array<unsigned,MaxGroups> opaqueOrder{};
        std::array<GlassDepthItem,MaxGroups> glassOrder{};
        unsigned opaqueCount=0u,glassCount=0u;
        if(isolated&&meshes_.size()>MaxGroups)return result;
        const bool shaderMono=mono&&cpu_.acVisual&&pbrReady_;
        const auto recordApi=[&](const char* api,HRESULT code) noexcept {
            if(FAILED(code)&&(!result.api||(!result.fatalDevice&&AcFatalDeviceResult(code)))){result.api=api;result.apiHr=code;}
            result.fatalDevice|=AcFatalDeviceResult(code);
            return code;
        };
        unsigned bodyParts=0;
        CaptureDevice captureDevice{device,result};
        if(glassRun){
            // Preserve the merged order across owners. Revalidate the
            // exact requested run against this immutable resource generation.
            const unsigned base=role_==SidecarRole::DashboardOverlay?MaxGroups:0u;
            if(glassRun->base!=base)return result;
            std::array<bool,MaxGroups> seen{};
            for(unsigned n=0;n<glassRun->count;++n){
                const auto& item=glassRun->items[n];
                if(item.index<base||item.index-base>=meshes_.size())return result;
                const unsigned i=item.index-base;
                const auto& m=meshes_[i];
                const auto* binding=DashboardFor(m);
                if(seen[i]||!m.glass||!DashboardOverlayMeshVisible(binding,dashboard,
                    embeddedNeedleMask,embeddedGearMask))return result;
                const auto meshWorld=AnimatedWorld(world,binding,dashboard);
                const float depth=ExternalGlassViewDepth(m.glassCenter,&meshWorld.m[0][0],
                    &view.m[0][0],projection._34);
                if(depth!=item.viewZ)return result;
                if(n){
                    const auto& previous=glassRun->items[n-1];
                    if(previous.viewZ<item.viewZ||
                        (previous.viewZ==item.viewZ&&previous.index>=item.index))return result;
                }
                seen[i]=true;glassOrder[glassCount++]={i,depth};
            }
            result.receipt.expectedMeshes=glassCount;
        }else for(unsigned i=0;i<meshes_.size();++i) {
            const auto& mesh=meshes_[i];
            if((phase==IsolatedMeshPass::OpaqueOnly&&mesh.glass)||
                (phase==IsolatedMeshPass::GlassOnly&&!mesh.glass))continue;
            const auto* binding=DashboardFor(mesh);
            if(!DashboardOverlayMeshVisible(binding,dashboard,embeddedNeedleMask,embeddedGearMask))
                continue;
            if(shaderMono){
                const bool digit=IsDashboardReadout(binding);
                const bool materialOk=mesh.material<cpu_.acMaterials.size()&&
                    cpu_.acMaterials[mesh.material].blended==mesh.glass;
                const bool base=materialOk && ResolveExternalTexture(textures_,textureAliases_.albedo,
                    cpu_.acMaterials[mesh.material].diffuse)!=nullptr;
                const auto admission=AdmitMonoPart(mesh.glass||digit,
                    mesh.vb&&mesh.ib&&mesh.vertexCount&&mesh.indexCount&&mesh.indexCount%3u==0u,
                    materialOk,base);
                if(admission==MonoPartAdmission::SkipDecoration){
                    if(!result.skipped++)result.firstSkipped=static_cast<int>(i);
                    continue;
                }
                if(admission==MonoPartAdmission::Reject){
                    result.stage="BODY_PREFLIGHT";result.mesh=i;result.material=mesh.material;return result;
                }
                if(!mesh.glass&&!binding)++bodyParts;
            }
            ++result.receipt.expectedMeshes;
            if(isolated){
                if(mesh.glass){
                    const D3DMATRIX meshWorld=AnimatedWorld(world,binding,dashboard);
                    glassOrder[glassCount++]={i,ExternalGlassViewDepth(
                        mesh.glassCenter,&meshWorld.m[0][0],&view.m[0][0],projection._34)};
                }else opaqueOrder[opaqueCount++]=i;
            }
        }
        if(shaderMono&&!bodyParts){result.stage="NO_OPAQUE_BODY";return result;}
        if(isolated){
            if(!glassRun)SortGlassBackToFront(glassOrder.data(),glassCount);
            if(!current())return result;
        }
        // Nothing drawable: do not mutate render state or quarantine GPU.
        if(result.receipt.expectedMeshes==0) {
            // A dashboard overlay with all needles/gear already embedded is
            // a valid no-op. An empty vehicle body is never a valid stage.
            if(isolated&&(role_==SidecarRole::DashboardOverlay||
                phase==IsolatedMeshPass::GlassOnly)&&current()){
                result.isolatedEyeComplete=true;result.receipt.stateRestored=true;result.hr=S_OK;
            }
            return result;
        }
        ExternalTextureRestoreWitness<IDirect3DBaseTexture9> stockTextures;
        using PipelineWitness=ExternalPipelineRestoreWitness<IDirect3DVertexShader9,
            IDirect3DPixelShader9,IDirect3DVertexDeclaration9,DWORD>;
        PipelineWitness stockPipeline;
        const bool witnessPbr=isolated&&pbrReady_;
        const bool acVisual=cpu_.acVisual&&pbrReady_;
        stockTextures.activeSlots=acVisual?4u:3u;
        ExternalPbrConstantState stockConstants,meshConstants;
        stockConstants.pixelRegisters=meshConstants.pixelRegisters=acVisual?6u:2u;
        // These states determine whether body/dashboard writes actual scene
        // depth and whether glass blends without occluding the track. Verify
        // physical values, not the last successful cached setter.
        using RasterBank=ExternalPhysicalStateBank<D3DRENDERSTATETYPE,DWORD,27>;
        RasterBank stockRaster{{D3DRS_ZENABLE,D3DRS_ZWRITEENABLE,D3DRS_ZFUNC,
            D3DRS_DEPTHBIAS,D3DRS_SLOPESCALEDEPTHBIAS,D3DRS_ALPHABLENDENABLE,
            D3DRS_BLENDOP,D3DRS_SRCBLEND,D3DRS_DESTBLEND,D3DRS_SEPARATEALPHABLENDENABLE,
            D3DRS_COLORWRITEENABLE,D3DRS_STENCILENABLE,
            D3DRS_SRGBWRITEENABLE,D3DRS_ALPHATESTENABLE,D3DRS_FOGENABLE,
            D3DRS_CLIPPING,D3DRS_CLIPPLANEENABLE,D3DRS_VERTEXBLEND,
            D3DRS_INDEXEDVERTEXBLENDENABLE,D3DRS_SCISSORTESTENABLE,D3DRS_FILLMODE,
            D3DRS_MULTISAMPLEMASK,D3DRS_CULLMODE,D3DRS_LIGHTING,
            D3DRS_WRAP0,D3DRS_WRAP1,D3DRS_WRAP2},{}};
        RasterBank meshRaster=stockRaster;
        using TransformBank=ExternalPhysicalStateBank<D3DTRANSFORMSTATETYPE,D3DMATRIX,3>;
        TransformBank stockTransforms{{D3DTS_WORLD,D3DTS_VIEW,D3DTS_PROJECTION},{}};
        TransformBank meshTransforms=stockTransforms;
        auto readRaster=[&](D3DRENDERSTATETYPE key,DWORD* value) noexcept {
            return SUCCEEDED(recordApi("GetRenderState",device->GetRenderState(key,value)));
        };
        auto writeRaster=[&](D3DRENDERSTATETYPE key,DWORD value) noexcept {
            return SUCCEEDED(recordApi("SetRenderState",device->SetRenderState(key,value)));
        };
        auto readTransform=[&](D3DTRANSFORMSTATETYPE key,D3DMATRIX* value) noexcept {
            return SUCCEEDED(recordApi("GetTransform",device->GetTransform(key,value)));
        };
        auto writeTransform=[&](D3DTRANSFORMSTATETYPE key,const D3DMATRIX& value) noexcept {
            return SUCCEEDED(recordApi("SetTransform",device->SetTransform(key,&value)));
        };
        // Initial and per-material fixed-function transforms are consumed
        // directly by D3D9. PBR consumes its separate VS constant witness.
        meshTransforms.values={world,view,projection};
        auto expectRaster=[&](bool glass,DWORD cull=D3DCULL_NONE) noexcept {
            meshRaster.values={D3DZB_TRUE,static_cast<DWORD>(glass?FALSE:TRUE),D3DCMP_LESSEQUAL,
                0u,0u,static_cast<DWORD>(glass?TRUE:FALSE),D3DBLENDOP_ADD,D3DBLEND_SRCALPHA,
                D3DBLEND_INVSRCALPHA,FALSE,
                D3DCOLORWRITEENABLE_RED|D3DCOLORWRITEENABLE_GREEN|
                    D3DCOLORWRITEENABLE_BLUE|D3DCOLORWRITEENABLE_ALPHA,FALSE,
                FALSE,FALSE,FALSE,TRUE,0u,D3DVBF_DISABLE,FALSE,FALSE,D3DFILL_SOLID,
                0xffffffffu,cull,FALSE,0u,0u,0u};
        };
        // Sampler identity alone cannot prove correct albedo/normal/ORM
        // sampling. Own the actual filter, address, mip and sRGB settings
        // touched by this mesh, and the fixed-function texture cascade.
        struct SamplerKey { unsigned slot; D3DSAMPLERSTATETYPE state; };
        using SamplingBank=ExternalPhysicalStateBank<SamplerKey,DWORD,32>;
        SamplingBank stockSampling{},meshSampling{};
        const unsigned samplingStages=acVisual?4u:witnessPbr?3u:1u;
        constexpr D3DSAMPLERSTATETYPE samplingKeys[]{
            D3DSAMP_ADDRESSU,D3DSAMP_ADDRESSV,D3DSAMP_MINFILTER,D3DSAMP_MAGFILTER,
            D3DSAMP_MIPFILTER,D3DSAMP_MAXMIPLEVEL,D3DSAMP_MIPMAPLODBIAS,D3DSAMP_SRGBTEXTURE};
        constexpr DWORD samplingValues[]{D3DTADDRESS_WRAP,D3DTADDRESS_WRAP,
            D3DTEXF_LINEAR,D3DTEXF_LINEAR,D3DTEXF_LINEAR,0u,0u,FALSE};
        stockSampling.activeCount=meshSampling.activeCount=8u*samplingStages;
        for(unsigned stage=0;stage<samplingStages;++stage)
            for(unsigned i=0;i<8u;++i){
                const auto k=stage*8u+i;
                stockSampling.keys[k]=meshSampling.keys[k]={stage,samplingKeys[i]};
                meshSampling.values[k]=samplingValues[i];
            }
        struct RoutingKey { unsigned stage; D3DTEXTURESTAGESTATETYPE state; };
        using RoutingBank=ExternalPhysicalStateBank<RoutingKey,DWORD,8>;
        RoutingBank stockRouting{{{{0,D3DTSS_RESULTARG},{0,D3DTSS_COLOROP},
            {0,D3DTSS_COLORARG1},{0,D3DTSS_ALPHAOP},{0,D3DTSS_ALPHAARG1},
            {0,D3DTSS_TEXCOORDINDEX},{0,D3DTSS_TEXTURETRANSFORMFLAGS},
            {1,D3DTSS_COLOROP}}},{}};
        RoutingBank meshRouting=stockRouting;
        meshRouting.values={D3DTA_CURRENT,D3DTOP_SELECTARG1,D3DTA_TEXTURE,
            D3DTOP_SELECTARG1,D3DTA_TEXTURE,0u,D3DTTFF_DISABLE,D3DTOP_DISABLE};
        auto readSampling=[&](SamplerKey key,DWORD* value) noexcept {
            return SUCCEEDED(recordApi("GetSamplerState",device->GetSamplerState(key.slot,key.state,value)));
        };
        auto writeSampling=[&](SamplerKey key,DWORD value) noexcept {
            return SUCCEEDED(recordApi("SetSamplerState",device->SetSamplerState(key.slot,key.state,value)));
        };
        auto readRouting=[&](RoutingKey key,DWORD* value) noexcept {
            return SUCCEEDED(recordApi("GetTextureStageState",device->GetTextureStageState(key.stage,key.state,value)));
        };
        auto writeRouting=[&](RoutingKey key,DWORD value) noexcept {
            return SUCCEEDED(recordApi("SetTextureStageState",device->SetTextureStageState(key.stage,key.state,value)));
        };
        auto expectWorldConstants=[&](const D3DMATRIX& w) noexcept {
            std::memcpy(meshConstants.vertex.data(),&w.m[0][0],16*sizeof(float));
            return ExternalCarPbrNormalMatrix(&w.m[0][0],meshConstants.vertex.data()+48);
        };
        ExternalPipelineRead<IDirect3DVertexShader9,IDirect3DPixelShader9,
            IDirect3DVertexDeclaration9,DWORD> meshPipeline;
        using Geometry=ExternalGeometryIdentity<IDirect3DVertexBuffer9,IDirect3DIndexBuffer9>;
        ExternalGeometryRestoreWitness<IDirect3DVertexBuffer9,IDirect3DIndexBuffer9> stockGeometry;
        auto readStream=[&](IDirect3DVertexBuffer9** vb,unsigned* offset,unsigned* stride) noexcept {
            return SUCCEEDED(recordApi("GetStreamSource",device->GetStreamSource(0,vb,offset,stride)));
        };
        auto readIndex=[&](IDirect3DIndexBuffer9** ib) noexcept {
            return SUCCEEDED(recordApi("GetIndices",device->GetIndices(ib)));
        };
        auto readFreq=[&](unsigned stream,unsigned* freq) noexcept {
            return SUCCEEDED(recordApi("GetStreamSourceFreq",device->GetStreamSourceFreq(stream,freq)));
        };
        auto writeStockGeometryPrefix=[&](const Geometry& g,unsigned known) noexcept {
            return RestoreExternalBindings(restorable,
                [&](){return known<1||SUCCEEDED(device->SetStreamSource(0,g.vertex,g.offset,g.stride));},
                [&](){return known<2||SUCCEEDED(device->SetIndices(g.index));},
                [&](){return known<3||SUCCEEDED(device->SetStreamSourceFreq(0,g.freq0));},
                [&](){return known<4||SUCCEEDED(device->SetStreamSourceFreq(1,g.freq1));});
        };
        auto writeStockGeometry=[&](const Geometry& g) noexcept {
            return writeStockGeometryPrefix(g,4);
        };
        auto readStockTexture=[&](unsigned slot,IDirect3DBaseTexture9** out) noexcept {
            return SUCCEEDED(recordApi("GetTexture",device->GetTexture(slot,out)));
        };
        auto writeStockTexture=[&](unsigned slot,IDirect3DBaseTexture9* texture) noexcept {
            return SUCCEEDED(recordApi("SetTexture",device->SetTexture(slot,texture)));
        };
        auto releaseStockCaptures=[&]() noexcept {
            stockGeometry.ReleaseCapture();stockTextures.ReleaseCapture();stockPipeline.ReleaseCapture();
        };
        Geometry expectedGeometry{}; // last mesh physically verified before a raw DIP
        bool offerMonoGeometry=false,offerStereoNullStride=false;
        auto restoreWholeStockState=[&]() noexcept {
            // Keep all original refs until the joint readback. A shader or
            // constant repair can otherwise change a released VB/texture,
            // leaving no safe way to recover the original stock binding.
            const auto geometry=stockGeometry.Identity();
            auto verifiedGeometry=geometry; // the proven physical return target, initially strict
            const auto textures=stockTextures.Identity();
            const auto pipeline=stockPipeline.Identity();
            auto auditRestore=[&](const char* bank,ExternalTextureRestoreResult state) noexcept {
                if(state!=ExternalTextureRestoreResult::Exact&&!result.restoreBank)result.restoreBank=bank;
                return state;
            };
            auto auditBank=[&](const char* bank,bool exact) noexcept {
                if(!exact&&!result.restoreBank)result.restoreBank=bank;
                return exact;
            };
            return FinishExternalStockStateRetained(restorable,
                [&](){
                    if(offerMonoGeometry||offerStereoNullStride){
                        const bool privateNullStrideOnly=offerStereoNullStride;
                        offerMonoGeometry=offerStereoNullStride=false; // never approve a corrective sweep after a failed joint witness
                        auto owner=[&](){return current()&&restorable()&&writerCurrent();};
                        const auto bank=ReturnMonoGeometry(geometry,expectedGeometry,owner,readStream,readIndex,readFreq,
                            [&](const Geometry& g){return RestoreExternalBindings(owner,
                                [&](){return SUCCEEDED(recordApi("SetStreamSource",device->SetStreamSource(0,g.vertex,g.offset,g.stride)));},
                                [&](){return SUCCEEDED(recordApi("SetIndices",device->SetIndices(g.index)));},
                                [&](){return SUCCEEDED(recordApi("SetStreamSourceFreq",device->SetStreamSourceFreq(0,g.freq0)));},
                                [&](){return SUCCEEDED(recordApi("SetStreamSourceFreq",device->SetStreamSourceFreq(1,g.freq1)));});},
                            result.monoGeometry,&verifiedGeometry,privateNullStrideOnly);
                        if(bank!=ExternalTextureRestoreResult::Exact){
                            // Recover old values as before if the original generation still owns them,
                            // without interpreting an unknown/failed transaction as a clean frame.
                            (void)stockGeometry.Recover(restorable,readStream,readIndex,readFreq,writeStockGeometry);
                        }
                        return auditRestore("GEOMETRY",bank);
                    }
                    return auditRestore("GEOMETRY",stockGeometry.Recover(restorable,readStream,readIndex,readFreq,writeStockGeometry));
                },
                [&](){return auditRestore("TEXTURES",stockTextures.Recover(restorable,readStockTexture,writeStockTexture));},
                [&](){
                    const auto pipelineResult=auditRestore("PIPELINE",stockPipeline.Recover(restorable,device));
                    const bool constantsExact=auditBank("CONSTANTS",!witnessPbr||stockConstants.Finish(restorable,device));
                    const bool transformsExact=auditBank("TRANSFORMS",stockTransforms.Recover(restorable,readTransform,writeTransform));
                    const bool rasterExact=auditBank("RASTER",stockRaster.Recover(restorable,readRaster,writeRaster));
                    const bool samplingExact=auditBank("SAMPLERS",stockSampling.Recover(restorable,readSampling,writeSampling));
                    const bool routingExact=auditBank("ROUTING",stockRouting.Recover(restorable,readRouting,writeRouting));
                    return constantsExact&&transformsExact&&rasterExact&&samplingExact&&routingExact?
                        pipelineResult:ExternalTextureRestoreResult::Dirty;
                },
                [&](){
                    return VerifyExternalGeometry(verifiedGeometry,restorable,readStream,readIndex,readFreq)&&
                        ExternalTextureRestoreWitness<IDirect3DBaseTexture9>::VerifyIdentity(
                            textures,restorable,readStockTexture,stockTextures.activeSlots)&&
                        PipelineWitness::VerifyIdentity(pipeline,restorable,device)&&
                        (!witnessPbr||stockConstants.Verify(restorable,device))&&
                        stockTransforms.Verify(restorable,readTransform)&&
                        stockRaster.Verify(restorable,readRaster)&&
                        stockSampling.Verify(restorable,readSampling)&&stockRouting.Verify(restorable,readRouting);
                },
                releaseStockCaptures);
        };
        // Capture before even the StateBlock creation: the stock texture
        // identities are independent of a successful driver Capture/Apply.
        // The legacy path retains its existing state-block behavior.
        if(isolated){
            // Do not release an earlier owner when a later getter fails.
            // Keep every successfully read prefix, and repair only those
            // known values before releasing any of the original COM refs.
            auto capture=[&](const char* name,auto&& fn) noexcept {
                result.stage=name;return fn();
            };
            const bool captured=capture("CAP_TEXTURE",[&](){return stockTextures.CaptureRetained(current,readStockTexture);})&&
                capture("CAP_GEOMETRY",[&](){return stockGeometry.CaptureRetained(current,readStream,readIndex,readFreq);})&&
                capture("CAP_PIPELINE",[&](){return stockPipeline.CaptureRetained(current,&captureDevice);})&&
                (!witnessPbr||capture("CAP_CONSTANTS",[&](){return stockConstants.Capture(current,&captureDevice);}))&&
                capture("CAP_RASTER",[&](){return stockRaster.Capture(current,readRaster);})&&
                capture("CAP_TRANSFORMS",[&](){return stockTransforms.Capture(current,readTransform);})&&
                capture("CAP_SAMPLERS",[&](){return stockSampling.Capture(current,readSampling);})&&
                capture("CAP_ROUTING",[&](){return stockRouting.Capture(current,readRouting);});
            if(!captured){
                result.restoreStage="INCOMPLETE_SNAPSHOT";
                RecoverExternalStockCaptureFailure(restorable,[&](){
                    stockGeometry.RecoverCaptured(restorable,readStream,readIndex,readFreq,writeStockGeometryPrefix);
                    stockTextures.RecoverCaptured(restorable,readStockTexture,writeStockTexture);
                    stockPipeline.RecoverCaptured(restorable,device);
                    if(witnessPbr)stockConstants.RecoverCaptured(restorable,device);
                    stockRaster.RecoverCaptured(restorable,readRaster,writeRaster);
                    stockTransforms.RecoverCaptured(restorable,readTransform,writeTransform);
                    stockSampling.RecoverCaptured(restorable,readSampling,writeSampling);
                    stockRouting.RecoverCaptured(restorable,readRouting,writeRouting);
                },[&](){
                    return stockGeometry.VerifyCaptured(restorable,readStream,readIndex,readFreq)&&
                        stockTextures.VerifyCaptured(restorable,readStockTexture)&&
                        stockPipeline.VerifyCaptured(restorable,device)&&
                        (!witnessPbr||stockConstants.VerifyCaptured(restorable,device))&&
                        stockRaster.VerifyCaptured(restorable,readRaster)&&
                        stockTransforms.VerifyCaptured(restorable,readTransform)&&
                        stockSampling.VerifyCaptured(restorable,readSampling)&&
                        stockRouting.VerifyCaptured(restorable,readRouting);
                },releaseStockCaptures);
                // A partial snapshot cannot certify fallback cleanliness,
                // even if every known value was repaired successfully.
                result.receipt.stateMayBeDirty=true;
                return result;
            }
        }
        // D3DSBT_ALL also snapshots native c64-c67. The external fixed
        // function/PBR path never owns these registers. Read a bounded
        // physical witness before Capture; a serial alone cannot detect a
        // silently corrupt Apply or COM Release.
        std::array<float,16> stockWvp{};
        auto verifyStockWvp=[&]() noexcept {
            if(!isolated)return true;
            std::array<float,16> actual{};
            return restorable()&&writerCurrent()&&
                SUCCEEDED(recordApi("GetVertexShaderConstantF64",device->GetVertexShaderConstantF(64,actual.data(),4)))&&
                restorable()&&writerCurrent()&&
                std::memcmp(actual.data(),stockWvp.data(),sizeof(stockWvp))==0;
        };
        result.stage="CAP_NATIVE_WVP";
        if(isolated&&(!current()||
            FAILED(recordApi("GetVertexShaderConstantF64",device->GetVertexShaderConstantF(64,stockWvp.data(),4)))||!current())){
            restoreWholeStockState();
            // No StateBlock was created, but the incomplete WVP witness
            // cannot certify a clean old-frame fallback.
            result.receipt.stateRestored=false;
            result.receipt.stateMayBeDirty=true;
            return result;
        }
        IDirect3DStateBlock9* saved=nullptr;
        result.stage="CAP_STATEBLOCK";
        if(!CaptureExternalDrawState(saved,stereoRetry_,
            [&](IDirect3DStateBlock9** out) noexcept {
                if(!current())return false;
                return SUCCEEDED(recordApi("CreateStateBlock",device->CreateStateBlock(D3DSBT_ALL,out)));
            },
            [&]() noexcept {return current()&&SUCCEEDED(recordApi("StateBlockCapture",saved->Capture()));},
            [&]() noexcept {saved->Release();},!isolated)){
            if(isolated){
                const bool recovered=restoreWholeStockState();
                const bool exact=recovered&&verifyStockWvp();
                result.restoreStage=exact?"RESTORED":"INCOMPLETE_STATEBLOCK";
                result.receipt.stateRestored=exact;
                result.receipt.stateMayBeDirty=!exact;
                if(exact&&current())isolatedRetry_.OnCleanStageFailure();
            }
            return result;
        }
        // A changed binding during StateBlock capture is not a new
        // original state: decline the mesh pass and run common restoration.
        result.stage="VERIFY_CAPTURE";
        HRESULT hr=(!isolated||(current()&&stockTextures.Verify(owned,readStockTexture)&&
            stockGeometry.Verify(owned,readStream,readIndex,readFreq)&&
            stockPipeline.Verify(owned,device)&&
            (!witnessPbr||stockConstants.Verify(owned,device))&&
            stockTransforms.Verify(owned,readTransform)&&stockRaster.Verify(owned,readRaster)&&
            stockSampling.Verify(owned,readSampling)&&stockRouting.Verify(owned,readRouting)&&
            verifyStockWvp()))?S_OK:E_FAIL;
        bool eyeProofOnlyFailure=false;
        // The isolated path uses a single descriptor for setup and proof.
        // Keep legacy setters unchanged until its independent guard is retired.
        bool configuredGlass=phase==IsolatedMeshPass::GlassOnly;
        const DWORD fvf=D3DFVF_XYZ|D3DFVF_NORMAL|D3DFVF_TEX1;
        // Re-establish the entire eye pipeline after a nested owner, not just
        // the texture cache. A successful nested Apply is not a new cache key.
        DWORD lastCull=D3DCULL_NONE;
        auto configureMeshPipeline=[&]() noexcept {
        result.stage="SETUP_PIPELINE";
        lastCull=D3DCULL_NONE; // a nested dashboard or new eye rebinds the setup raster bank
        meshPipeline.Release();
        if(isolated){
            expectRaster(configuredGlass);
            meshTransforms.values={world,view,projection};
            if(!current()||FAILED(recordApi("SetVertexShader",device->SetVertexShader(nullptr)))||
                !current()||FAILED(recordApi("SetPixelShader",device->SetPixelShader(nullptr)))||
                !current()||FAILED(recordApi("SetStreamSourceFreq",device->SetStreamSourceFreq(0,1u)))||
                !current()||FAILED(recordApi("SetStreamSourceFreq",device->SetStreamSourceFreq(1,1u)))||
                !current()||FAILED(recordApi("SetFVF",device->SetFVF(fvf)))||
                // A fully programmable desktop KN5 reads VS constants, not native fixed-function
                // transforms, and its pixel shader supersedes the FFP cascade. Keep both stock
                // snapshots/readbacks intact; do not perturb those unrelated native states.
                (!shaderMono&&!meshTransforms.Apply(current,writeTransform))||
                !meshRaster.Apply(current,writeRaster)||
                (!shaderMono&&!meshRouting.Apply(current,writeRouting))||
                !meshSampling.Apply(current,writeSampling)||
                (witnessPbr&&(!current()||
                    FAILED(pbrShaders_.BindGuarded(device,world,view,projection,current)))))
                hr=E_FAIL;
        }else{
        if(!current() || FAILED(device->SetVertexShader(nullptr)) ||
           !current() || FAILED(device->SetPixelShader(nullptr)) ||
           // A private raw DIP represents exactly one mesh, never native
           // hardware instances. D3DSBT_ALL restores the original dividers.
           !current() || FAILED(device->SetStreamSourceFreq(0,1u)) ||
           !current() || FAILED(device->SetStreamSourceFreq(1,1u)) ||
           !current() || FAILED(device->SetFVF(fvf)) ||
           !current() || FAILED(device->SetTransform(D3DTS_WORLD,&world)) ||
           !current() || FAILED(device->SetTransform(D3DTS_VIEW,&view)) ||
           !current() || FAILED(device->SetTransform(D3DTS_PROJECTION,&projection)) ||
           !current() || FAILED(device->SetRenderState(D3DRS_ZENABLE,D3DZB_TRUE)) ||
           !current() || FAILED(device->SetRenderState(D3DRS_ZWRITEENABLE,TRUE)) ||
           !current() || FAILED(device->SetRenderState(D3DRS_ZFUNC,D3DCMP_LESSEQUAL)) ||
           // Native shadow/sky passes may leave a nonzero depth bias.
           // External car must use actual game depth; D3D9 FLOAT-as-DWORD zero.
           !current() || FAILED(device->SetRenderState(D3DRS_DEPTHBIAS,0u)) ||
           !current() || FAILED(device->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS,0u)) ||
           !current() || FAILED(device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE)) ||
           // Transparent glass uses source-over ADD, independent of the
           // preceding flare/sky pass blend equation.
           !current() || FAILED(device->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_ADD)) ||
           !current() || FAILED(device->SetRenderState(D3DRS_SRGBWRITEENABLE,FALSE)) ||
           !current() || FAILED(device->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE)) ||
           !current() || FAILED(device->SetRenderState(D3DRS_STENCILENABLE,FALSE)) ||
           !current() || FAILED(device->SetRenderState(D3DRS_FOGENABLE,FALSE)) ||
           // The original fixed-function scene may leave a HUD/sky clipping
           // or matrix-blend state active. Our XYZ|NORMAL|TEX1 sidecar has
           // neither blend weights nor indices, and must clip at the stereo
           // frustum rather than rasterize behind-eye geometry.
           // These states are restored by the D3DSBT_ALL block below.
           !current() || FAILED(device->SetRenderState(D3DRS_CLIPPING,TRUE)) ||
           !current() || FAILED(device->SetRenderState(D3DRS_CLIPPLANEENABLE,0u)) ||
           !current() || FAILED(device->SetRenderState(D3DRS_VERTEXBLEND,D3DVBF_DISABLE)) ||
           !current() || FAILED(device->SetRenderState(D3DRS_INDEXEDVERTEXBLENDENABLE,FALSE)) ||
           !current() || FAILED(device->SetRenderState(D3DRS_SCISSORTESTENABLE,FALSE)) ||
           !ConfigureExternalRasterCoverage(
               [&]() { return current()&&SUCCEEDED(device->SetRenderState(
                   D3DRS_FILLMODE,D3DFILL_SOLID)); },
               [&]() { return current()&&SUCCEEDED(device->SetRenderState(
                   D3DRS_MULTISAMPLEMASK,0xffffffffu)); }) ||
           !current() || FAILED(device->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE)) ||
           !current() || FAILED(device->SetRenderState(D3DRS_LIGHTING,FALSE)) ||
           !current() || FAILED(device->SetRenderState(D3DRS_COLORWRITEENABLE,
                  D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN |
                  D3DCOLORWRITEENABLE_BLUE | D3DCOLORWRITEENABLE_ALPHA)) ||
           !ConfigureExternalTextureRouting(
               [&]() { return current()&&SUCCEEDED(device->SetTextureStageState(
                   0,D3DTSS_RESULTARG,D3DTA_CURRENT)); },
               [&](unsigned coordinate) {
                   constexpr D3DRENDERSTATETYPE states[]{
                       D3DRS_WRAP0,D3DRS_WRAP1,D3DRS_WRAP2};
                   return current()&&SUCCEEDED(device->SetRenderState(states[coordinate],0u));
               }) ||
           !current() || FAILED(device->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1)) ||
           !current() || FAILED(device->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_TEXTURE)) ||
           !current() || FAILED(device->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1)) ||
           !current() || FAILED(device->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_TEXTURE)) ||
           !current() || FAILED(device->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,0)) ||
           !current() || FAILED(device->SetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE)) ||
           // A native car or sky shader may have enabled stages 1..7.
           // Stop the cascade explicitly after our textured stage 0.
           !current() || FAILED(device->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE)) ||
           !current() || FAILED(device->SetSamplerState(0,D3DSAMP_ADDRESSU,D3DTADDRESS_WRAP)) ||
           !current() || FAILED(device->SetSamplerState(0,D3DSAMP_ADDRESSV,D3DTADDRESS_WRAP)) ||
           !current() || FAILED(device->SetSamplerState(0,D3DSAMP_MINFILTER,D3DTEXF_LINEAR)) ||
           !current() || FAILED(device->SetSamplerState(0,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR)) ||
           !current() || FAILED(device->SetSamplerState(0,D3DSAMP_MIPFILTER,D3DTEXF_LINEAR)) ||
           // Game HUD/sky draws may leave a nonzero minimum mip-level.
           // A 1024px HQ albedo would otherwise be sampled as low-resolution.
           !current() || FAILED(device->SetSamplerState(0,D3DSAMP_MAXMIPLEVEL,0u)) ||
           !current() || FAILED(device->SetSamplerState(0,D3DSAMP_MIPMAPLODBIAS,0u)) ||
           !current() || FAILED(device->SetSamplerState(0,D3DSAMP_SRGBTEXTURE,FALSE)))
            hr=E_FAIL;
        if(SUCCEEDED(hr) && pbrReady_) {
            if(!current() || FAILED(device->SetRenderState(D3DRS_SRGBWRITEENABLE,FALSE)) ||
               !current() || FAILED(device->SetSamplerState(1,D3DSAMP_ADDRESSU,D3DTADDRESS_WRAP)) ||
               !current() || FAILED(device->SetSamplerState(1,D3DSAMP_ADDRESSV,D3DTADDRESS_WRAP)) ||
               !current() || FAILED(device->SetSamplerState(2,D3DSAMP_ADDRESSU,D3DTADDRESS_WRAP)) ||
               !current() || FAILED(device->SetSamplerState(2,D3DSAMP_ADDRESSV,D3DTADDRESS_WRAP)) ||
               !current() || FAILED(device->SetSamplerState(1,D3DSAMP_MINFILTER,D3DTEXF_LINEAR)) ||
               !current() || FAILED(device->SetSamplerState(1,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR)) ||
               !current() || FAILED(device->SetSamplerState(1,D3DSAMP_MIPFILTER,D3DTEXF_LINEAR)) ||
               !current() || FAILED(device->SetSamplerState(2,D3DSAMP_MINFILTER,D3DTEXF_LINEAR)) ||
               !current() || FAILED(device->SetSamplerState(2,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR)) ||
               !current() || FAILED(device->SetSamplerState(2,D3DSAMP_MIPFILTER,D3DTEXF_LINEAR)) ||
               // Original sky/HUD shaders may have changed the inherited
               // min-mip/LOD bias on samplers 1 and 2. Explicitly reset
               // both normal and packed ORM samplers for crisp PBR details.
               !current() || FAILED(device->SetSamplerState(1,D3DSAMP_MAXMIPLEVEL,0u)) ||
               !current() || FAILED(device->SetSamplerState(2,D3DSAMP_MAXMIPLEVEL,0u)) ||
               !current() || FAILED(device->SetSamplerState(1,D3DSAMP_MIPMAPLODBIAS,0u)) ||
               !current() || FAILED(device->SetSamplerState(2,D3DSAMP_MIPMAPLODBIAS,0u)) ||
               !current() || FAILED(device->SetSamplerState(1,D3DSAMP_SRGBTEXTURE,FALSE)) ||
               !current() || FAILED(device->SetSamplerState(2,D3DSAMP_SRGBTEXTURE,FALSE)) ||
               !current() || FAILED(pbrShaders_.BindGuarded(device,world,view,projection,current))) {
                // Never draw a broken normal map or silently switch a
                // PBR asset to a different, unlit material path.
                hr=E_FAIL;
            }
        }
        } // unchanged legacy configuration
            if(witnessPbr&&SUCCEEDED(hr)){
                std::memcpy(meshConstants.vertex.data()+16,&view.m[0][0],16*sizeof(float));
                std::memcpy(meshConstants.vertex.data()+32,&projection.m[0][0],16*sizeof(float));
                if(!expectWorldConstants(world))hr=E_FAIL;
            }
            if(isolated&&SUCCEEDED(hr)){
                if(!meshPipeline.Capture(current,device)||
                    meshPipeline.value.vertex!=(pbrReady_?pbrShaders_.VertexShader():nullptr)||
                    meshPipeline.value.pixel!=(pbrReady_?pbrShaders_.PixelShader():nullptr)||
                    !meshPipeline.value.declaration||meshPipeline.value.fvf!=fvf)hr=E_FAIL;
            }
            if(isolated)meshTransforms.values={world,view,projection};
            return SUCCEEDED(hr)&&current();
        };
        if(SUCCEEDED(hr)&&!configureMeshPipeline())hr=E_FAIL;
        float eye[4]{};
        // Use the identical affine inverse as shader bind and R7 stereo
        // updates. Do not overwrite the correct eye with the old rigid-only
        // transpose approximation during the first material bind.
        if(pbrReady_&&SUCCEEDED(hr)&&
            !ExternalPbrEyeConstants(&view.m[0][0],0.f,eye))hr=E_FAIL;
        // Imported OVC mesh order is not depth order. Keep opaque input
        // order; sort only transparent meshes far-to-near in the latched
        // center camera. This stack buffer is bounded by the parser's 512
        // mesh limit, with no per-eye allocations or texture replacement.
        if(!isolated&&phase!=IsolatedMeshPass::OpaqueOnly&&SUCCEEDED(hr)&&current())for(unsigned i=0;i<meshes_.size();++i) {
            const auto& m=meshes_[i];
            if(m.glass && glassCount<glassOrder.size()) {
                const auto* binding=DashboardFor(m);
                if(!DashboardOverlayMeshVisible(binding,dashboard,
                        embeddedNeedleMask,embeddedGearMask))continue;
                // Sort using the same animated transform as the DIP.
                const D3DMATRIX meshWorld=AnimatedWorld(world,binding,dashboard);
                glassOrder[glassCount++]={i,ExternalGlassViewDepth(
                    m.glassCenter,&meshWorld.m[0][0],&view.m[0][0],
                    projection._34)};
            }
        }
        if(!isolated)SortGlassBackToFront(glassOrder.data(),glassCount);
        // Cache only within one isolated eye/phase StateBlock. Raw DIPs do
        // not mutate D3D9 transforms, textures or blend state. Never carry
        // these keys across an Apply, Reset, eye, or legacy hooked draw.
        D3DMATRIX lastWorld=world;
        unsigned lastMaterial=~0u;
        ExternalTextureBindCache<IDirect3DTexture9> textureBinding{};
        textureBinding.activeSlots=acVisual?4u:3u;
        auto bindTexture=[&](unsigned slot,IDirect3DTexture9* texture) noexcept {
            return textureBinding.Bind(slot,texture,isolated!=nullptr,current,
                [&](unsigned stage,IDirect3DTexture9* value) noexcept {
                    return SUCCEEDED(recordApi("SetTexture",device->SetTexture(stage,value)));
                });
        };
        // The renderer invokes this after its native-current callbacks, not
        // at material setup time. Only the local GPU generation is queried
        // here: no recursive native validation between sampler readbacks.
        auto verifyMaterial=[&]() noexcept {
            if(!owned()||!writerCurrent())return false;
            return PipelineWitness::VerifyIdentity(meshPipeline.value,owned,device)&&
                VerifyExternalGeometry(expectedGeometry,owned,readStream,readIndex,readFreq)&&
                textureBinding.Verify(acVisual?15u:pbrReady_?7u:1u,owned,
                [&](unsigned slot,IDirect3DTexture9* expected) noexcept {
                    IDirect3DBaseTexture9* actual=nullptr;
                    const HRESULT get=device->GetTexture(slot,&actual);
                    const bool match=SUCCEEDED(get)&&actual==expected;
                    if(actual)actual->Release();
                    return match&&owned();
                })&&meshRaster.Verify(owned,readRaster)&&
                meshSampling.Verify(owned,readSampling)&&
                (witnessPbr||meshRouting.Verify(owned,readRouting))&&
                (witnessPbr?meshConstants.Verify(owned,device):meshTransforms.Verify(owned,readTransform))&&writerCurrent();
        };
        bool lastGlass=configuredGlass,passBound=isolated!=nullptr&&SUCCEEDED(hr),
            interleaveDirty=false,interleaveFailed=false;
        if(SUCCEEDED(hr))for(unsigned pass=phase==IsolatedMeshPass::GlassOnly?1u:0u;
            pass<(phase==IsolatedMeshPass::OpaqueOnly?1u:2u)&&SUCCEEDED(hr);++pass) {
          if(pass==1u&&between){
            // The nested dashboard uses its own StateBlock and restores
            // the body state. Any nested failure vetoes both private eyes.
            if(!current()||!verifyStockWvp()||!between->draw(between->context,interleaveDirty)||
                interleaveDirty||!current()||!verifyStockWvp()){interleaveFailed=true;hr=E_FAIL;break;}
            // The dashboard has independently bound its shaders, transforms,
            // samplers and raster state. Re-establish the body pipeline before
            // glass; discard every pre-Apply cache, including animated world.
            // If there is no glass in this immutable plan, no body
            // raster follows the dashboard. The outer StateBlock still
            // restores and verifies the original stock pipeline.
            if(isolated&&!glassCount)break;
            configuredGlass=true;
            if(!configureMeshPipeline()){hr=E_FAIL;break;}
            lastWorld=world;
            lastMaterial=~0u;passBound=false;textureBinding.Invalidate();
            // Setup already installed the exact glass state. The next
            // material still binds independently, but no duplicate pass writes.
            if(isolated){passBound=true;lastGlass=configuredGlass;}
          }
          for(unsigned order=0;order<(pass?glassCount:(isolated?opaqueCount:meshes_.size()));++order) {
            if(!current()){hr=E_FAIL;break;}
            // Reset/ResetEx can retire meshes_ synchronously inside any
            // driver setter. Keep only a POD snapshot of the selected
            // mesh (borrowed COM pointers, never dereferenced after loss
            // of generation). Do not hold a vector element reference
            // across driver calls, even if they return S_OK.
            const unsigned index=pass?glassOrder[order].index:(isolated?opaqueOrder[order]:order);
            if(index>=meshes_.size()){hr=E_FAIL;break;}
            const auto m=meshes_[index];
            result.mesh=static_cast<int>(index);result.material=static_cast<int>(m.material);result.stage="MESH_STATE";
            if(!MeshInDrawPass(m.glass,pass)){
                if(isolated){hr=E_FAIL;break;}
                continue;
            }
            // The prepared GPU owner is immutable, but never let a bad
            // material index or incomplete VB/IB enter the raw raster path.
            if(isolated&&(!m.vb||!m.ib||!m.vertexCount||!m.indexCount||
                m.indexCount%3u||m.material>=(cpu_.acVisual?cpu_.acMaterials.size():MaxMaterials))){
                hr=E_FAIL;break;
            }
            const DashboardBinding* binding=DashboardFor(m);
            if(!DashboardOverlayMeshVisible(binding,dashboard,embeddedNeedleMask,embeddedGearMask)){
                if(isolated){hr=E_FAIL;break;}
                continue;
            }
            const D3DMATRIX meshWorld=AnimatedWorld(world,binding,dashboard);
            // Opaque first, then tagged translucent glass. Transparent glass
            // must not write the depth buffer or hide the track from cockpit.
            if(!isolated||std::memcmp(&lastWorld,&meshWorld,sizeof(meshWorld))!=0) {
                if(!current() || (!shaderMono&&FAILED(device->SetTransform(D3DTS_WORLD,&meshWorld))) ||
                   (pbrReady_ && (!current() || FAILED(pbrShaders_.SetWorldGuarded(device,meshWorld,current))))) {
                    hr=E_FAIL;break;
                }
                if(!current()){hr=E_FAIL;break;}
                if(witnessPbr&&!expectWorldConstants(meshWorld)){hr=E_FAIL;break;}
                if(isolated)meshTransforms.values[0]=meshWorld;
                lastWorld=meshWorld;
            }
            // Use the actual per-mesh world and this eye's matrices. Guessing a
            // winding, or treating unknown handedness as two-sided, can hide the road.
            DWORD requiredCull=D3DCULL_NONE;
            // Authored KN5 fronts include paint and alpha-tested decals.
            // Generated dashboard ink has no source winding; keep it two-sided.
            if(isolated&&acVisual&&!IsDashboardReadout(binding)) {
                const auto policy=AcGlassCullFace(true,true,&meshWorld.m[0][0],
                    &view.m[0][0],&projection.m[0][0]);
                if(policy==AcCullFace::Unproven){hr=E_FAIL;break;}
                requiredCull=policy==AcCullFace::Clockwise?D3DCULL_CW:D3DCULL_CCW;
            }
            if(!isolated||!passBound||lastGlass!=m.glass||lastCull!=requiredCull) {
                if((lastCull!=requiredCull&&(!current()||
                       FAILED(recordApi("SetRenderState",device->SetRenderState(D3DRS_CULLMODE,requiredCull))))) ||
                   !current() || FAILED(recordApi("SetRenderState",device->SetRenderState(D3DRS_ZWRITEENABLE,m.glass?FALSE:TRUE))) ||
                   !current() || FAILED(recordApi("SetRenderState",device->SetRenderState(D3DRS_ALPHABLENDENABLE,m.glass?TRUE:FALSE))) ||
                   (!isolated&&(
                    !current() || FAILED(recordApi("SetRenderState",device->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA))) ||
                    !current() || FAILED(recordApi("SetRenderState",device->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA))) ||
                    !current() || FAILED(recordApi("SetRenderState",device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE,FALSE)))))) {
                    hr=E_FAIL;break;
                }
                if(!current()){hr=E_FAIL;break;}
                if(isolated)expectRaster(m.glass,requiredCull);
                lastCull=requiredCull;lastGlass=m.glass;passBound=true;
            }
            if(!current() || FAILED(recordApi("SetStreamSource",device->SetStreamSource(0,m.vb,0,sizeof(Vertex)))) ||
               !current() || FAILED(recordApi("SetIndices",device->SetIndices(m.ib))) || !current()) {hr=E_FAIL;break;}
            const bool bindMaterial=!isolated||lastMaterial!=m.material;
            // An adjacent mesh with the same material keeps the proven
            // texture-cache identity; do not resolve aliases again. The
            // physical verification at every DIP remains mandatory.
            if(bindMaterial&&acVisual){
                result.stage="MATERIAL";
                if(!isolated||m.material>=cpu_.acMaterials.size()){hr=E_FAIL;break;}
                // Resolve and snapshot material data before touching the
                // driver. Its callbacks can synchronously retire the owner.
                const auto material=cpu_.acMaterials[m.material];
                const unsigned indices[]{material.diffuse,material.normal,material.maps,material.detail};
                IDirect3DTexture9* maps[4]{};
                bool complete=material.blended==m.glass;
                for(unsigned stage=0;stage<4;++stage){
                    if(indices[stage]==~0u){if(!stage)complete=false;continue;}
                    maps[stage]=ResolveExternalTexture(textures_,textureAliases_.albedo,indices[stage]);
                    if(!maps[stage]){
                        if(shaderMono&&stage)++result.optionalMaps;
                        else complete=false;
                    }
                }
                const unsigned flags=(maps[1]?AcMaterial::Normal:0u)|
                    (maps[2]?AcMaterial::Maps:0u)|(maps[3]?AcMaterial::Detail:0u);
                float constants[24]{};
                if(!complete||!AcMaterial::PixelConstants(material.params,eye,flags,
                        material.blended,material.alphaTested,constants)||
                   !bindTexture(0,maps[0])||!bindTexture(1,maps[1])||
                   !bindTexture(2,maps[2])||!bindTexture(3,maps[3])||
                   !current()||FAILED(recordApi("SetPixelShaderConstantF",device->SetPixelShaderConstantF(0,constants,6)))||!current()){
                    hr=E_FAIL;break;
                }
                std::memcpy(meshConstants.pixel.data(),constants,sizeof(constants));
            }else if(bindMaterial){
                auto* albedo=ResolveExternalTexture(textures_,textureAliases_.albedo,m.material);
                if(!albedo||!bindTexture(0,albedo)){hr=E_FAIL;break;}
            }
            if(bindMaterial&&pbrReady_&&!acVisual) {
                if(m.material>=cpu_.pbrMaterials.size()){hr=E_FAIL;break;}
                const auto& p=cpu_.pbrMaterials[m.material];
                auto* normal=ResolveExternalTexture(normals_,textureAliases_.normal,m.material);
                auto* orm=ResolveExternalTexture(orms_,textureAliases_.orm,m.material);
                if((!p.normal.dds.empty()&&!normal)||(!p.orm.dds.empty()&&!orm)||
                    (orm&&textureAliases_.orm[m.material]>=ormLuminance_.size())){
                    hr=E_FAIL;break;
                }
                const float factors[4]{p.roughness,p.metallic,p.normalScale,
                                       normal?1.f:0.f};
                const float eyeOrm[4]{eye[0],eye[1],eye[2],
                                      orm?(ormLuminance_[textureAliases_.orm[m.material]]?2.f:1.f):0.f};
                if(!bindTexture(1,normal) || !bindTexture(2,orm) ||
                   !current() || FAILED(recordApi("SetPixelShaderConstantF",device->SetPixelShaderConstantF(0,factors,1))) ||
                   !current() || FAILED(recordApi("SetPixelShaderConstantF",device->SetPixelShaderConstantF(1,eyeOrm,1)))) {
                    hr=E_FAIL;break;
                }
                if(witnessPbr){
                    std::memcpy(meshConstants.pixel.data(),factors,sizeof(factors));
                    std::memcpy(meshConstants.pixel.data()+4,eyeOrm,sizeof(eyeOrm));
                }
            }
            if(!current()){hr=E_FAIL;break;}
            lastMaterial=m.material;
            if(isolated) {
                // Count real raw DIPs, without pretending each eye was a
                // complete legacy stereo submission. No live-eye hook runs.
                if(!current()){hr=E_FAIL;break;}
                expectedGeometry={m.vb,m.ib,0u,static_cast<unsigned>(sizeof(Vertex)),1u,1u};
                ++result.receipt.attemptedMeshes;
                result.receipt.possiblySubmitted=true;
                result.stage="SUBMIT";
                hr=isolated->draw(isolated->context,m.vertexCount,m.indexCount/3,&verifyMaterial,
                    [](void* context) noexcept {
                        return (*static_cast<decltype(verifyMaterial)*>(context))();
                    });
                if(SUCCEEDED(hr)&&current())++result.receipt.submittedMeshes;
                else {hr=E_FAIL;break;}
                continue;
            }
            ExternalStereoMeshReceipt physical{};
            physical.expectedPose=expectedPose;
            ScopedExternalStereoMeshReceipt eyeScope(physical);
            // The R7 renderer may re-upload this exact shader's c4/c8 and
            // pixel c1 for each eye. The identity scope never tags game draws.
            ScopedExternalPbrStereo pbrEyeScope(
                pbrReady_?pbrShaders_.VertexShader():nullptr,
                pbrReady_?pbrShaders_.PixelShader():nullptr);
            // Scope only the physical DIP, never shader/RT/StateBlock setup.
            // A native draw re-entering during preparation retains its owner.
            OutRunVR::GameSemantic::ScopedExternalVehicleSemantic externalScope;
            const unsigned priorAttempts=result.receipt.attemptedMeshes;
            const unsigned priorSubmissions=result.receipt.submittedMeshes;
            result.receipt.possiblySubmitted=true;
            ++result.receipt.attemptedMeshes;
            const HRESULT dipHr=device->DrawIndexedPrimitive(
                D3DPT_TRIANGLELIST,0,0,m.vertexCount,0,m.indexCount/3);
            if(SUCCEEDED(dipHr))++result.receipt.submittedMeshes;
            const bool provenNoDraw=FAILED(dipHr) &&
                CanFallbackAfterNoExternalRaster(physical,priorAttempts,
                                                  priorSubmissions);
            if(provenNoDraw)result.receipt.possiblySubmitted=false;
            const bool stereoComplete=physical.Complete();
            result.receipt.lastEyeFailure=ClassifyExternalEyeFailure(physical);
            result.receipt.lastEyeReports=physical.reports;
            if(stereoComplete)++result.receipt.verifiedStereoMeshes;
            if((SUCCEEDED(dipHr) && !stereoComplete) || provenNoDraw)
                eyeProofOnlyFailure=!physical.rightDrawFailed &&
                    !physical.deviceRestoreFailed;
            hr=stereoComplete?dipHr:E_FAIL;
            if(FAILED(hr))break;
          }
        }
        const auto applySaved=[&]() {
            // A logical frame/pose change aborts raster but does not retire
            // a still-owned state block. Restore it unless Reset retired it.
            // D3DSBT_ALL contains the game's c64 registers even though
            // this sidecar never writes them. Never Apply an obsolete
            // snapshot over a newer native writer. Still run the explicit
            // independent geometry/material/pipeline recovery below.
            if(!restorable()||!writerCurrent()||!verifyStockWvp())return E_FAIL;
            // A silent c64 change during material/raster/Release must not
            // be erased by Apply and then misreported as a clean restore.
            const HRESULT restore=recordApi("StateBlockApply",saved->Apply());
            return writerCurrent()&&SUCCEEDED(restore)&&verifyStockWvp()?restore:E_FAIL;
        };
        // Release the temporary external declaration/shader references
        // before Apply, so any release side effect is covered by stock restore.
        meshPipeline.Release();
        const HRESULT restore=applySaved();
        saved->Release();
        if(isolated) {
            // Apply and even Release can leave a wrong sampler installed.
            // Repair only while the original owner is restorable. A repaired
            // sampler does not certify the other StateBlock state, so any
            // observed mismatch still poisons the old candidate/frame.
            offerMonoGeometry=shaderMono&&bodyParts&&!between&&!glassRun&&SUCCEEDED(restore)&&SUCCEEDED(hr)&&
                !result.api&&!result.fatalDevice&&!interleaveDirty&&!interleaveFailed&&
                result.receipt.expectedMeshes!=0&&result.receipt.attemptedMeshes==result.receipt.expectedMeshes&&
                result.receipt.submittedMeshes==result.receipt.expectedMeshes&&current()&&verifyStockWvp();
            // The managed R7 ordered AC transaction owns a private eye, and
            // must complete opaque and glass for BOTH eyes before publication.
            // Only a fully submitted shader KN5 body phase with an originally
            // unbound stream may certify the same dormant stride semantics as
            // the confirmed desktop path. Keep active VB, other geometry
            // fields, all witnesses and the pair/outer graph gates strict.
            offerStereoNullStride=!mono&&isolated->privateAcEye<2u&&
                kn5Body_&&cpu_.acVisual&&pbrReady_&&role_==SidecarRole::Vehicle&&expectedPose!=0&&
                (phase==IsolatedMeshPass::OpaqueOnly||phase==IsolatedMeshPass::GlassOnly)&&
                !between&&!glassRun&&!stockGeometry.Identity().vertex&&
                SUCCEEDED(restore)&&SUCCEEDED(hr)&&!result.api&&!result.fatalDevice&&
                !interleaveDirty&&!interleaveFailed&&result.receipt.expectedMeshes!=0&&
                result.receipt.attemptedMeshes==result.receipt.expectedMeshes&&
                result.receipt.submittedMeshes==result.receipt.expectedMeshes&&current()&&verifyStockWvp();
            const bool jointRestore=restoreWholeStockState();
            // The native admission callback is also reentrant. Invoke it
            // before the final physical witness, not after declaring clean.
            const bool recovered=SUCCEEDED(restore)&&restorable()&&!interleaveDirty&&jointRestore;
            const bool rasterCurrent=recovered&&current();
            const bool wvpExact=verifyStockWvp();
            const bool stateOk=recovered&&wvpExact;
            result.restoreStage=FAILED(restore)?"APPLY_OR_OWNER":!jointRestore?"JOINT_READBACK":
                !wvpExact?"NATIVE_WVP":interleaveDirty?"NESTED":"RESTORED";
            result.receipt.stateRestored=stateOk;
            result.receipt.stateMayBeDirty=!stateOk;
            result.isolatedEyeComplete=stateOk&&rasterCurrent&&SUCCEEDED(hr)&&
                result.receipt.expectedMeshes!=0&&
                result.receipt.attemptedMeshes==result.receipt.expectedMeshes&&
                result.receipt.submittedMeshes==result.receipt.expectedMeshes;
            result.hr=result.isolatedEyeComplete?S_OK:E_FAIL;
            // Only a real, clean failure of this still-current private
            // draw is retryable. Present/Reset/selection retirement must
            // not penalize a newer owner, and dirty state is handled by R7.
            if(stateOk&&!interleaveFailed&&!result.isolatedEyeComplete&&rasterCurrent)
                isolatedRetry_.OnCleanStageFailure();
            return result; // a discarded private eye is not corrupt OVC data
        }
        result.receipt.drawSucceeded=SUCCEEDED(hr) &&
            result.receipt.expectedMeshes!=0 &&
            result.receipt.submittedMeshes==result.receipt.expectedMeshes &&
            result.receipt.verifiedStereoMeshes==result.receipt.expectedMeshes;
        result.receipt.stateRestored=SUCCEEDED(restore);
        // A failed StateBlock Apply can leave the next original callback
        // using external-car shaders/textures/depth settings. Keep the current
        // native callback suppressed even when no DIP was submitted.
        result.receipt.stateMayBeDirty=FAILED(restore);
        result.hr=FAILED(hr)?hr:(result.receipt.drawSucceeded?restore:E_FAIL);
        if(FAILED(result.hr)) {
            if(eyeProofOnlyFailure && result.receipt.stateRestored) {
                // Stereo loss is a frame issue, not proof that the OVC
                // textures/VBs are corrupt. Keep stock visible during
                // cooldown and retry a bounded interval later.
                stereoRetry_.OnSoftStereoFailure();
            } else {
                QuarantineFailedSubmission(device);
            }
        }
        return result;
    }
};
inline GpuOwner& GlobalGpu() noexcept {static GpuOwner owner{SidecarRole::Vehicle};return owner;}
inline GpuOwner& GlobalDashboardGpu() noexcept {
    static GpuOwner owner{SidecarRole::DashboardOverlay};return owner;
}
inline AcMode AcLaunchMode() noexcept {
    static const auto value=[](){
        wchar_t mode[3]{},enabled[2]{};
        return AcRequested(Kn5LaunchValue(L"OUTRUN_AC_MODE",mode),
            Kn5LaunchValue(L"OUTRUN_AC_ALL_VIEWS",enabled));
    }();
    return value;
}
inline bool AcStereoMode() noexcept {return AcLaunchMode()==AcMode::Stereo;}
inline bool AcDesktopMode() noexcept {return AcLaunchMode()==AcMode::Desktop;}
inline bool AcManagerSource(int model) noexcept {
    if(model<0||model>=30||AcLaunchMode()==AcMode::Off)return false;
    return ReadKn5Launch(true,static_cast<unsigned char>(model)).kind==Kn5Source::Kind::Manager&&
        PbrExternalStereoProbeActive()&&!FixedFunctionExternalStereoProbeActive();
}
} // OutRunVR::DinoSidecar

namespace OutRunVRStereo {
// Native replacement is deliberately separate from the permanently disabled
// legacy live-DIP path. Admission requires an actual private scene receipt.
bool NativeVehicleReplacementBackendReady() noexcept;
const char* NativeVehicleReplacementBlockReason() noexcept;
void RetireRepeatedNativeVehicle(std::uintptr_t player) noexcept;
bool BeginNativeVehicleReplacement(IDirect3DDevice9* device,
    const OutRunVR::DinoSidecar::ExternalVehicleStageInput& input,
    OutRunVR::DinoSidecar::NativeVehicleStockReplay& replay) noexcept;
OutRunVR::DinoSidecar::IsolatedStageResult FinishNativeVehicleReplacement(
    IDirect3DDevice9* device,const OutRunVR::DinoSidecar::ExternalVehicleStageInput& input,
    const OutRunVR::DinoSidecar::NativeVehicleStockReplay& replay) noexcept;
// Ordered native queue boundary: opaque/dashboard before the first queue,
// glass after the third. Only the final native receipt may publish the pair.
bool StageNativeVehicleQueueBoundary(IDirect3DDevice9* device,
    const OutRunVR::DinoSidecar::ExternalVehicleStageInput& input,
    OutRunVR::DinoSidecar::NativeVehicleStockReplay& replay,bool before) noexcept;
// A1/A2: renders the selected body/optional dashboard into the existing
// replayed private scene pair. Never changes the live render target pixels.
OutRunVR::DinoSidecar::IsolatedStageResult StageExternalVehiclePair(
    IDirect3DDevice9* device,
    const OutRunVR::DinoSidecar::ExternalVehicleStageInput& input) noexcept;
}