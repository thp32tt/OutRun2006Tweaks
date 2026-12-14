#pragma once
#include "dino_external_d3d9.hpp"
#include "../state/state_block_tracker.hpp"

namespace OutRunVR::DinoSidecar {
// Scoped to the canonical player (or menu selection) leaf only. No physical
// XR owner, no fabricated pose and no change to the original gameplay model.
// Main colour/depth references exist only for the original render callback.
struct AcMonoRaster final {
    using Self=AcMonoRaster;
    using CurrentFn=bool (*)(const Self&) noexcept;
    AcMonoGroups groups{};
    CurrentFn sourceCurrent=nullptr;
    std::uintptr_t owner=0;
    int camera=-1;
    AcSceneWitness scene{};
    bool preview=false;
    std::uint64_t epoch=0,generation=0;
    IDirect3DDevice9* device=nullptr;
    IDirect3DSurface9* colour=nullptr;
    IDirect3DSurface9* depth=nullptr;
    D3DVIEWPORT9 viewport{};
    D3DMATRIX world{},view{},projection{};
    DashboardTelemetry sample{};
    bool dirty=false,partial=false;
    AcMonoRaster()=default;
    AcMonoRaster(const Self&)=delete;
    Self& operator=(const Self&)=delete;
    ~AcMonoRaster(){
        if(depth)depth->Release();
        if(colour)colour->Release();
    }
    bool Generation() const noexcept {
        return GlobalGpu().CandidateResourceCurrent(device,FerrariModelSlot::GenericId,
            AcMenuVariant(groups.model),generation,epoch,preview);
    }
    bool Current() const noexcept {
        return sourceCurrent&&sourceCurrent(*this)&&!groups.failed&&Generation()&&
            !OutRunVR::State::StateBlockTracker::Recording();
    }
    bool Attachments() const noexcept {
        if(!Current()||!MainBackbufferActive(device))return false;
        IDirect3DSurface9 *rt=nullptr,*ds=nullptr;
        D3DVIEWPORT9 now{};
        const bool ok=SUCCEEDED(device->GetRenderTarget(0,&rt))&&rt&&rt==colour&&
            SUCCEEDED(device->GetDepthStencilSurface(&ds))&&ds&&ds==depth&&
            SUCCEEDED(device->GetViewport(&now))&&!std::memcmp(&now,&viewport,sizeof(now));
        if(ds)ds->Release();
        if(rt)rt->Release();
        return ok&&Current();
    }
    bool Capture() noexcept {
        return Current()&&MainBackbufferActive(device)&&
            SUCCEEDED(device->GetRenderTarget(0,&colour))&&colour&&
            SUCCEEDED(device->GetDepthStencilSurface(&depth))&&depth&&
            SUCCEEDED(device->GetViewport(&viewport))&&viewport.Width&&viewport.Height&&
            viewport.MinZ>=0.f&&viewport.MaxZ<=1.f&&viewport.MinZ<viewport.MaxZ&&
            Attachments();
    }
    bool Draw() noexcept {
        if(!Attachments())return false;
        IsolatedEyeRaster raster{this,
            [](void* p) noexcept{return static_cast<Self*>(p)->Current();},
            [](void* p) noexcept{return static_cast<Self*>(p)->Generation();},
            [](void* p,UINT vertices,UINT triangles,void* data,
                IsolatedEyeRaster::MaterialCheck material) noexcept->HRESULT {
                auto& tx=*static_cast<Self*>(p);
                if(!triangles||!vertices||!tx.Attachments()||!material||!material(data)||
                    !tx.Current())return E_FAIL;
                const auto hr=tx.device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,vertices,0,triangles);
                return SUCCEEDED(hr)&&tx.Current()?hr:E_FAIL;
            },true};
        auto& gpu=GlobalGpu();
        const auto result=gpu.DrawNativeScene(device,world,view,projection,sample,0,
            epoch,0,0,&raster);
        const bool ok=result.isolatedEyeComplete&&result.receipt.stateRestored&&
            !result.receipt.stateMayBeDirty&&Attachments();
        dirty=result.receipt.stateMayBeDirty;
        partial=!ok&&result.receipt.possiblySubmitted;
        // A clean-state partial draw has already revoked this frame's seed.
        // Requiring Current() here would silently reduce the device quarantine
        // to a 120-frame retry. Verify the actual owner *after* GpuOperation
        // unwinds, independently of that expired seed. Never retire a reset's
        // successor, even if it reuses this exact D3D device and car.
        if((partial||dirty)&&generation&&gpu.CandidateResourceGeneration(device,
            FerrariModelSlot::GenericId,AcMenuVariant(groups.model))==generation)
            gpu.QuarantineUnsafeFrame(device);
        return ok;
    }
    bool Omit(bool owned) noexcept {
        if(!groups.active)return false;
        // Physical D3D failures cannot be rolled back inside BeginScene. Never
        // count a partial as a replacement; disable it for following frames.
        return groups.Admit(owned,Attachments(),[&](){return Draw();});
    }
};
inline thread_local AcMonoRaster* ActiveAcMonoRaster=nullptr;
struct ScopedAcMono final {
    AcMonoRaster* previous=ActiveAcMonoRaster;
    explicit ScopedAcMono(AcMonoRaster& tx) noexcept {
        if(previous)previous->groups.failed=tx.groups.failed=true;
        ActiveAcMonoRaster=&tx;
    }
    ~ScopedAcMono(){ActiveAcMonoRaster=previous;}
    ScopedAcMono(const ScopedAcMono&)=delete;
    ScopedAcMono& operator=(const ScopedAcMono&)=delete;
};
} // namespace OutRunVR::DinoSidecar
