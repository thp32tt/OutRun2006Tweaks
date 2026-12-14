#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>
#include "external_car_isolated_transaction.hpp"

namespace OutRunVR::DinoSidecar {
// Verified retail 46BF8C -> 469600; only the three model queues are
// eligible. The original function, its state updates, shadows, lighting,
// and all original physical draws remain running exactly once.
// 405220..405249 initializes the 256-entry queue; 405047..405076
// appends exactly one 0x3c-byte record and its sorted-list pointer.
// Use the populated record count, not the allocation capacity.
constexpr bool NativeQueueEntryInPool(std::uint32_t count,std::uint32_t capacity,
    std::uintptr_t pool,std::uintptr_t entry) noexcept {
    return count&&count<=capacity&&capacity<=0x100u&&pool&&entry>=pool&&
        (entry-pool)%0x3cu==0&&(entry-pool)/0x3cu<count;
}
// Canonical retail OR2006C2C.exe (SHA256 68ceb386829066f8455b9d027320af962584321f3e2e8a79c72841495a6134c3).
// 469600 selects one of 30 records through 5B2F68. The three queue
// groups use the explicit object fields below, not a prefix-only heuristic.
struct NativeModelProfile { std::uint32_t prefix, parts[3]; };
inline constexpr NativeModelProfile NativeModelProfiles[30]={
    {0x10000u, {0x60000u, 0x38e001u, 0x3c01ffeu}}, // 0
    {0x20000u, {0x60u, 0x38fu, 0x3c00u}}, // 1
    {0x30000u, {0x60000u, 0x78e001u, 0x7801ffeu}}, // 2
    {0xa0000u, {0x60000u, 0x78e001u, 0x7801ffeu}}, // 3
    {0x50000u, {0x60000u, 0x78e001u, 0x7801ffeu}}, // 4
    {0x40000u, {0x60000u, 0x218e001u, 0x1e01ffeu}}, // 5
    {0x70000u, {0x60000u, 0x78e001u, 0x7801ffeu}}, // 6
    {0x80000u, {0x60000u, 0x18e001u, 0x1e01ffeu}}, // 7
    {0x90000u, {0x60000u, 0x78e001u, 0x7801ffeu}}, // 8
    {0xb0000u, {0x60u, 0x38fu, 0x3c00u}}, // 9
    {0x60000u, {0x60000u, 0x78e001u, 0x7801ffeu}}, // 10
    {0x14a0000u, {0x60000u, 0x78e001u, 0x7801ffeu}}, // 11
    {0x14b0000u, {0x60000u, 0x18e001u, 0x1e01ffeu}}, // 12
    {0x14c0000u, {0x60000u, 0x38e001u, 0x3c01ffeu}}, // 13
    {0x14d0000u, {0x60000u, 0x28e001u, 0x3c01ffeu}}, // 14
    {0x14e0000u, {0x60000u, 0x38e001u, 0x3c01ffeu}}, // 15
    {0x14f0000u, {0x60u, 0x38fu, 0x3c00u}}, // 16
    {0x1500000u, {0x60000u, 0x78e001u, 0x7801ffeu}}, // 17
    {0x1570000u, {0x60000u, 0x78e001u, 0x7801ffeu}}, // 18
    {0x1520000u, {0x60000u, 0x78e001u, 0x7801ffeu}}, // 19
    {0x1510000u, {0x60000u, 0x18e001u, 0x1e01ffeu}}, // 20
    {0x1540000u, {0x60000u, 0x78e001u, 0x7801ffeu}}, // 21
    {0x1550000u, {0x60000u, 0x18e001u, 0x1e01ffeu}}, // 22
    {0x1560000u, {0x60000u, 0x78e001u, 0x7801ffeu}}, // 23
    {0x1580000u, {0x60u, 0x38fu, 0x3c00u}}, // 24
    {0x1530000u, {0x60000u, 0x78e001u, 0x7801ffeu}}, // 25
    {0x1590000u, {0x60000u, 0x78e001u, 0x7801ffeu}}, // 26
    {0x15a0000u, {0x60000u, 0x18e001u, 0x1e01ffeu}}, // 27
    {0x15b0000u, {0x60000u, 0x38e001u, 0x3c01ffeu}}, // 28
    {0x15c0000u, {0x60000u, 0x28e001u, 0x3c01ffeu}}, // 29
};
constexpr const NativeModelProfile* NativeModelProfileFor(int model) noexcept {
    return model>=0&&model<30?&NativeModelProfiles[model]:nullptr;
}
inline constexpr unsigned NativeModelFields[3][16]={
    {0xa,0xe},
    {0,6,0x12,0x18,0x19,0x1f,0x20,0x21},
    {0x22,0x23,0x24,0x25,0x2a,0x2b,0x2c,0x2d,0x32,0x33,0x34,0x35,0x3a,0x3b,0x3c,0x3d}
};
inline constexpr unsigned NativeModelFieldCounts[3]={2,8,16};
inline bool NativeModelLayoutMatches(int model,const std::uint32_t* layout,unsigned count) noexcept {
    const auto* profile=NativeModelProfileFor(model);
    if(!profile||!layout||count<0x3eu)return false;
    for(unsigned group=0;group<3;++group){
        std::uint32_t observed=0;
        for(unsigned i=0;i<NativeModelFieldCounts[group];++i){
            const auto id=layout[NativeModelFields[group][i]];
            if(id==0xffffffffu)continue;
            const auto part=id&0xffffu;
            if((id&0xffff0000u)!=profile->prefix||part>=32u)return false;
            const auto bit=std::uint32_t{1}<<part;
            if(observed&bit)return false;
            observed|=bit;
        }
        if(observed!=profile->parts[group])return false;
    }
    return true;
}
// Actual API shape, not inferred pixel equality. Unknown legacy shapes
// can pair individually but may never accumulate a same-eye burst.
enum class NativeAuxiliaryRasterKind : unsigned { Unknown,Primitive,Indexed,PrimitiveUP,IndexedUP,Stretch,Fill,Clear };
struct NativeAuxiliaryRasterShape {
    NativeAuxiliaryRasterKind kind=NativeAuxiliaryRasterKind::Unknown;
    std::uint32_t args[10]{};
    bool Known() const noexcept {return kind!=NativeAuxiliaryRasterKind::Unknown;}
    bool Same(const NativeAuxiliaryRasterShape& rhs) const noexcept {
        if(kind!=rhs.kind)return false;
        for(unsigned i=0;i<10;++i)if(args[i]!=rhs.args[i])return false;
        return true;
    }
};
inline thread_local NativeAuxiliaryRasterShape ActiveNativeAuxiliaryRasterShape{};
struct ScopedNativeAuxiliaryRasterShape {
    NativeAuxiliaryRasterShape previous;
    explicit ScopedNativeAuxiliaryRasterShape(NativeAuxiliaryRasterShape shape) noexcept:
        previous(ActiveNativeAuxiliaryRasterShape){ActiveNativeAuxiliaryRasterShape=shape;}
    ~ScopedNativeAuxiliaryRasterShape(){ActiveNativeAuxiliaryRasterShape=previous;}
    ScopedNativeAuxiliaryRasterShape(const ScopedNativeAuxiliaryRasterShape&)=delete;
    ScopedNativeAuxiliaryRasterShape& operator=(const ScopedNativeAuxiliaryRasterShape&)=delete;
};
// Distinct eye-specific RTT objects may serve the same attachment role.
enum class NativeAuxiliaryRasterDomain : unsigned { Main,Offscreen,CopyToScene,CopyToAuxiliary };
// Compare the logical input graph, not eye-specific COM addresses.
// An eye-independent input must be the same *published content*, not just
// another texture with the same sampler topology. Numeric identities avoid
// extending COM lifetime across the native physical FIFO.
struct NativeSharedAuxiliaryInput {
    std::uint64_t creation=0,revision=0;
    bool Valid() const noexcept {return creation&&revision;}
    bool Same(const NativeSharedAuxiliaryInput& rhs) const noexcept {
        return Valid()&&rhs.Valid()&&creation==rhs.creation&&revision==rhs.revision;
    }
};
// Normalize the paired allocation index, never the COM address.
// Zero denotes a live-scene/unused edge; another role fails the native FIFO.
constexpr std::uint8_t NativeSceneCopyRole(unsigned slot) noexcept {
    return static_cast<std::uint8_t>(slot/2u+1u);
}
// Value-only layout of a physically proved attachment. Pair roles are
// allocation indices, not proof that the two eyes use equivalent surfaces.
struct NativeAuxiliaryAttachmentLayout {
    std::uint32_t width=0,height=0,format=0,samples=0,quality=0;
    template<class Desc>
    static NativeAuxiliaryAttachmentLayout From(const Desc& d) noexcept {
        return {static_cast<std::uint32_t>(d.Width),static_cast<std::uint32_t>(d.Height),
            static_cast<std::uint32_t>(d.Format),static_cast<std::uint32_t>(d.MultiSampleType),
            static_cast<std::uint32_t>(d.MultiSampleQuality)};
    }
    bool Same(const NativeAuxiliaryAttachmentLayout& rhs) const noexcept {
        return width==rhs.width&&height==rhs.height&&format==rhs.format&&
            samples==rhs.samples&&quality==rhs.quality;
    }
};
struct NativeAuxiliaryInputGraph {
    std::uint32_t color=0,depth=0,shared=0;
    // For each scene-dependent sampler, one-based index of its first
    // occurrence. Distinguishes a duplicate binding from a second RTT.
    std::uint8_t aliases[21]{};
    bool captured=false,mainDepthAbsent=false;
    std::uint8_t sceneRoles[21]{},outputRoles[4]{};
    NativeSharedAuxiliaryInput sharedInputs[21]{};
    // One layout per normalized logical scene role, not per sampler.
    // Color and INTZ may share a role but never a physical attachment.
    NativeAuxiliaryAttachmentLayout sampledColor[4]{},sampledDepth[4]{},
        outputColor[4]{},outputDepth{},copySource{},copyDestination{};
    std::uint32_t viewport[4]{},depthRange[2]{};
    std::int32_t scissor[4]{};
    std::uint8_t retainedDepthRole=0;
    // Explicit writes do not raster the bound graph. Compare its logical
    // same-eye ownership independently of the explicit source/destination.
    std::uint8_t boundRoles[4]{},boundDepthRole=0,boundColorValidMask=0;
    NativeAuxiliaryAttachmentLayout boundColor[4]{},boundDepth{};
    std::uint32_t depthSeedFlags=0;
    bool rasterCaptured=false;
    // The deferred full clear is part of the producer, not a draw count.
    NativeAuxiliaryRasterShape initialization{};
    // Value-only geometry proof. No extra COM lifetime or IPC layout.
    template<class Viewport,class Scissor>
    void CaptureRaster(const Viewport& vp,const Scissor& clip) noexcept {
        rasterCaptured=true;
        viewport[0]=vp.X;viewport[1]=vp.Y;viewport[2]=vp.Width;viewport[3]=vp.Height;
        std::memcpy(&depthRange[0],&vp.MinZ,sizeof(float));
        std::memcpy(&depthRange[1],&vp.MaxZ,sizeof(float));
        scissor[0]=clip.left;scissor[1]=clip.top;scissor[2]=clip.right;scissor[3]=clip.bottom;
    }
    template<class Viewport,class Scissor>
    bool MatchesRaster(const Viewport& vp,const Scissor& clip) const noexcept {
        return rasterCaptured&&viewport[0]==vp.X&&viewport[1]==vp.Y&&
            viewport[2]==vp.Width&&viewport[3]==vp.Height&&
            !std::memcmp(&depthRange[0],&vp.MinZ,sizeof(float))&&
            !std::memcmp(&depthRange[1],&vp.MaxZ,sizeof(float))&&
            scissor[0]==clip.left&&scissor[1]==clip.top&&
            scissor[2]==clip.right&&scissor[3]==clip.bottom;
    }
    bool Same(const NativeAuxiliaryInputGraph& rhs) const noexcept {
        if(captured!=rhs.captured||mainDepthAbsent!=rhs.mainDepthAbsent||
            color!=rhs.color||depth!=rhs.depth||shared!=rhs.shared||
            rasterCaptured!=rhs.rasterCaptured||retainedDepthRole!=rhs.retainedDepthRole||
            depthSeedFlags!=rhs.depthSeedFlags||!outputDepth.Same(rhs.outputDepth)||
            boundDepthRole!=rhs.boundDepthRole||boundColorValidMask!=rhs.boundColorValidMask||!boundDepth.Same(rhs.boundDepth)||
            !copySource.Same(rhs.copySource)||!copyDestination.Same(rhs.copyDestination)||
            !initialization.Same(rhs.initialization))return false;
        for(unsigned i=0;i<21;++i){
            if(aliases[i]!=rhs.aliases[i]||sceneRoles[i]!=rhs.sceneRoles[i])return false;
            if((shared&(std::uint32_t{1}<<i))&&!sharedInputs[i].Same(rhs.sharedInputs[i]))return false;
        }
        for(unsigned i=0;i<4;++i){
            if(outputRoles[i]!=rhs.outputRoles[i]||!sampledColor[i].Same(rhs.sampledColor[i])||
                !sampledDepth[i].Same(rhs.sampledDepth[i])||!outputColor[i].Same(rhs.outputColor[i])||
                viewport[i]!=rhs.viewport[i]||scissor[i]!=rhs.scissor[i]||
                boundRoles[i]!=rhs.boundRoles[i]||!boundColor[i].Same(rhs.boundColor[i]))return false;
        }
        if(depthRange[0]!=rhs.depthRange[0]||depthRange[1]!=rhs.depthRange[1])return false;
        return true;
    }
};
struct NativeAuxiliaryDrawIdentity {
    unsigned scope=0,producer=0;
    const void* queueNode=nullptr;
    std::uint64_t queueEpoch=0,lensEpoch=0;
    bool queued=false,passenger=false;
    NativeAuxiliaryRasterShape shape{};
    NativeAuxiliaryRasterDomain domain=NativeAuxiliaryRasterDomain::Main;
    unsigned attachmentRole=0;
    NativeAuxiliaryInputGraph inputs{};
    bool Same(const NativeAuxiliaryDrawIdentity& rhs) const noexcept {
        return scope==rhs.scope&&producer==rhs.producer&&queueNode==rhs.queueNode&&
            queueEpoch==rhs.queueEpoch&&lensEpoch==rhs.lensEpoch&&
            queued==rhs.queued&&passenger==rhs.passenger&&shape.Same(rhs.shape)&&
            domain==rhs.domain&&attachmentRole==rhs.attachmentRole&&inputs.Same(rhs.inputs);
    }
};
// Per-native-leaf value receipt, with no borrowed COM state. Both mesh
// phases must use the same camera and private raster rectangle even when
// intervening native auxiliary passes change the live viewport/scissor.
// Local render evidence only. Capture actual event identities, not the
// camera's small mode alone. A later event can reuse that same mode, lane
// or model. Raw addresses are compared only, never retained for dereference.
struct AcSceneWitness {
    enum class Phase { Closed, Start, Race, Goal };
    Phase phase=Phase::Closed;
    std::uintptr_t player=0,camera=0;
    int mode=-1,model=-1;
    bool Same(const AcSceneWitness& other) const noexcept {
        return phase==other.phase&&player==other.player&&camera==other.camera&&
            mode==other.mode&&model==other.model;
    }
    template<class Car,class Cam>
    static AcSceneWitness Capture(Phase p,const Car* car,const Cam* view) noexcept {
        if(p==Phase::Closed||!car||!view)return {};
        return {p,reinterpret_cast<std::uintptr_t>(car),reinterpret_cast<std::uintptr_t>(view),
                static_cast<int>(view->cam_mode_34A),static_cast<int>(car->car_kind_11)};
    }
};
struct ExternalVehicleStageInput;
struct NativeVehicleStageRaster {
    // Freeze the native input before the first stock body omission.
    // This is local render-thread evidence, not a host/IPC structure.
    float world[16]{},centerView[16]{},centerProjection[16]{};
    std::uint64_t bodyGeneration=0,dashboardGeneration=0,nativeFrame=0,pose=0;
    std::uintptr_t player=0;
    bool (*nativeCurrent)(const ExternalVehicleStageInput&) noexcept=nullptr;
    bool (*publishCurrent)(const ExternalVehicleStageInput&) noexcept=nullptr;
    unsigned slot=0,carId=0;
    int acCamera=-1;
    AcSceneWitness acScene{};
    bool acAlternate=false;
    float speedKph=0.f,rpm=0.f;
    std::uint32_t gear=0;
    bool dashboardValid=false;
    bool includeDashboard=false,inputCaptured=false;
    float view[2][16]{},projection[2][16]{};
    std::uint32_t viewport[4]{};
    float minZ=0,maxZ=1;
    std::int32_t scissor[4]{};
    bool valid=false;
    // Snapshot only value inputs and callback identities, never a borrowed
    // pointer to the caller's temporary input or device state.
    template<class Input>
    static NativeVehicleStageRaster Capture(const Input& input) noexcept {
        NativeVehicleStageRaster saved{};
        static_assert(sizeof(saved.world)==sizeof(input.world));
        static_assert(sizeof(saved.centerView)==sizeof(input.centerView));
        static_assert(sizeof(saved.centerProjection)==sizeof(input.centerProjection));
        std::memcpy(saved.world,&input.world,sizeof(saved.world));
        std::memcpy(saved.centerView,&input.centerView,sizeof(saved.centerView));
        std::memcpy(saved.centerProjection,&input.centerProjection,sizeof(saved.centerProjection));
        saved.bodyGeneration=input.bodyGeneration;saved.dashboardGeneration=input.dashboardGeneration;
        saved.nativeFrame=input.nativeFrame;saved.pose=input.pose;saved.player=input.player;
        saved.nativeCurrent=input.nativeCurrent;saved.publishCurrent=input.publishCurrent;
        saved.slot=static_cast<unsigned>(input.slot);saved.carId=input.carId;saved.acCamera=input.acCamera;
        saved.acScene=input.acScene;saved.acAlternate=input.acAlternate;
        saved.speedKph=input.dashboard.speedKph;saved.rpm=input.dashboard.rpm;
        saved.gear=input.dashboard.gear;saved.dashboardValid=input.dashboard.valid;
        saved.includeDashboard=input.includeDashboard;saved.inputCaptured=true;
        return saved;
    }
    template<class Input>
    bool Matches(const Input& input) const noexcept {
        return inputCaptured&&bodyGeneration==input.bodyGeneration&&
            dashboardGeneration==input.dashboardGeneration&&nativeFrame==input.nativeFrame&&
            pose==input.pose&&player==input.player&&nativeCurrent==input.nativeCurrent&&
            publishCurrent==input.publishCurrent&&slot==static_cast<unsigned>(input.slot)&&carId==input.carId&&
            acScene.Same(input.acScene)&&acAlternate==input.acAlternate&&
            acCamera==input.acCamera&&includeDashboard==input.includeDashboard&&dashboardValid==input.dashboard.valid&&gear==input.dashboard.gear&&
            !std::memcmp(&speedKph,&input.dashboard.speedKph,sizeof(float))&&
            !std::memcmp(&rpm,&input.dashboard.rpm,sizeof(float))&&
            !std::memcmp(world,&input.world,sizeof(world))&&
            !std::memcmp(centerView,&input.centerView,sizeof(centerView))&&
            !std::memcmp(centerProjection,&input.centerProjection,sizeof(centerProjection));
    }
};
// Render-thread only: keep the admission projection and MRT layout across
// the original native callback, including its offscreen producer gaps.
struct NativeVehicleStereoWitness {
    float fov[2][4]{};
    std::uint64_t pose=0;
    unsigned targets=0;
    float eyeOffset[2][3]{},eyeOrientation[2][4]{};
    float effectiveOrientation[2][4]{},effectivePosition[2][3]{};
    bool fullCaptured=false;
    template<class Stereo>
    bool Capture(const Stereo& stereo,unsigned slots) noexcept {
        static_assert(sizeof(fov)==2*sizeof(stereo.eyeFov[0]));
        fullCaptured=false;pose=0;targets=0;
        if(!stereo.valid||!stereo.poseSequence||!slots||slots>4)return false;
        std::memcpy(fov,&stereo.eyeFov[0],sizeof(fov));
        pose=stereo.poseSequence;targets=slots;
        return true;
    }
    template<class Stereo>
    bool Matches(const Stereo& stereo,unsigned slots) const noexcept {
        return pose&&targets&&targets<=4&&targets==slots&&stereo.valid&&
            pose==stereo.poseSequence&&
            !std::memcmp(fov,&stereo.eyeFov[0],sizeof(fov));
    }
    // Actual R7 owns the entire latched eye sample, not only FOV.
    template<class Stereo>
    bool CaptureFull(const Stereo& stereo,unsigned slots) noexcept {
        if(!Capture(stereo,slots))return false;
        static_assert(sizeof(eyeOffset)==sizeof(stereo.eyeOffset));
        static_assert(sizeof(eyeOrientation)==sizeof(stereo.eyeOrientation));
        static_assert(sizeof(effectiveOrientation)==sizeof(stereo.effectiveEyeOrientation));
        static_assert(sizeof(effectivePosition)==sizeof(stereo.effectiveEyePosition));
        std::memcpy(eyeOffset,stereo.eyeOffset,sizeof(eyeOffset));
        std::memcpy(eyeOrientation,stereo.eyeOrientation,sizeof(eyeOrientation));
        std::memcpy(effectiveOrientation,stereo.effectiveEyeOrientation,sizeof(effectiveOrientation));
        std::memcpy(effectivePosition,stereo.effectiveEyePosition,sizeof(effectivePosition));
        fullCaptured=true;return true;
    }
    template<class Stereo>
    bool MatchesFull(const Stereo& stereo,unsigned slots) const noexcept {
        return fullCaptured&&Matches(stereo,slots)&&
            !std::memcmp(eyeOffset,stereo.eyeOffset,sizeof(eyeOffset))&&
            !std::memcmp(eyeOrientation,stereo.eyeOrientation,sizeof(eyeOrientation))&&
            !std::memcmp(effectiveOrientation,stereo.effectiveEyeOrientation,sizeof(effectiveOrientation))&&
            !std::memcmp(effectivePosition,stereo.effectiveEyePosition,sizeof(effectivePosition));
    }
};
struct NativeVehicleStockReplay {
    IsolatedVehicleKey key{};
    NativeVehicleStereoWitness stereoWitness{};
    bool (*stereoCurrent)(const NativeVehicleStereoWitness&) noexcept=nullptr;
    mutable bool stereoRevoked=false;
    // Standalone receipt accounting does not own renderer metadata.
    // R7 admission and its stage boundaries require a bound witness.
    bool StereoCurrent() const noexcept {
        // Do not allow a transient mismatch to regain authority later in
        // the same native leaf, even if a callback restores the old FOV.
        if(stereoRevoked)return false;
        const bool ok=!stereoWitness.pose?stereoCurrent==nullptr:
            stereoCurrent&&stereoCurrent(stereoWitness);
        if(!ok)stereoRevoked=true;
        return ok;
    }
    bool StereoAdmitted() const noexcept {
        return stereoWitness.pose==key.pose&&key.pose&&stereoCurrent&&StereoCurrent();
    }
    unsigned opened=0,closed=0,physicalDepth=0,physicalEntries=0;
    // Upper HUD/world owners must close their physical restore before a
    // balanced raw-eye FIFO can authorize a queue boundary or publication.
    unsigned outerRasterScopes=0;
    unsigned omitted[2]{},entryOmitted[2]{};
    std::uint64_t nextRasterTicket=0,openRasterTicket=0;
    std::uint64_t ReserveRasterTicket() noexcept {
        if(!AuxiliaryOwner()||openRasterTicket||++nextRasterTicket==0){failed=true;return 0;}
        return openRasterTicket=nextRasterTicket;
    }
    bool ConsumeRasterTicket(std::uint64_t token) noexcept {
        if(!AuxiliaryOwner()||!token||openRasterTicket!=token){failed=true;return false;}
        openRasterTicket=0;return true;
    }
    unsigned auxiliary[2]{},entryAuxiliary[2]{};
    // A proven eye-independent stock producer executes once and is
    // shared by both candidate scenes. It is not a synthetic eye pair.
    unsigned sharedAuxiliary=0,entrySharedAuxiliary=0;
    void RecordSharedAuxiliary() noexcept {
        if(!AuxiliaryOwner()||openRasterTicket||pendingAuxCount){failed=true;return;}
        if(++sharedAuxiliary==0)failed=true;
    }
    // Bounded FIFO of completed physical submissions. Never match across
    // entries or reorder draws. No allocation on the native render path.
    static constexpr unsigned AuxiliaryCapacity=64;
    unsigned pendingAuxEye=2,pendingAuxHead=0,pendingAuxCount=0;
    NativeAuxiliaryDrawIdentity pendingAux[AuxiliaryCapacity]{};
    void RecordAuxiliary(unsigned eye,const NativeAuxiliaryDrawIdentity& source) noexcept {
        if(!AuxiliaryOwner()||eye>=2||openRasterTicket){failed=true;return;}
        if(!pendingAuxCount||pendingAuxEye==eye){
            if(pendingAuxCount==AuxiliaryCapacity||
                (pendingAuxCount&&(!source.shape.Known()||!pendingAux[pendingAuxHead].shape.Known()))){
                failed=true;return;
            }
            if(!pendingAuxCount)pendingAuxEye=eye;
            pendingAux[(pendingAuxHead+pendingAuxCount)%AuxiliaryCapacity]=source;
            ++pendingAuxCount;
        }else{
            if(!pendingAux[pendingAuxHead].Same(source)){failed=true;return;}
            pendingAux[pendingAuxHead]={};
            pendingAuxHead=(pendingAuxHead+1)%AuxiliaryCapacity;
            if(!--pendingAuxCount){pendingAuxEye=2;pendingAuxHead=0;}
        }
        ++auxiliary[eye];
    }
    int model=-1;
    // Opt-in ordered native queue staging. The leaf owns the input and
    // callback context until the original function returns. No COM owner
    // or pointer to a transient queue entry survives the leaf.
    bool orderedStage=false,opaqueStaged=false,glassStaged=false;
    // The native queue callback returns bool, but a physical restore
    // failure is not a clean admission decline. Retain that distinction
    // for Finish and the existing native diagnostics.
    bool dirtyStageRestore=false;
    NativeVehicleStageRaster stageRaster{};
    void* stageContext=nullptr;
    bool (*stageBoundary)(void*,NativeVehicleStockReplay&,bool) noexcept=nullptr;
    bool group=false,failed=false;
    // 469600 vm=2 draws the exact non-faded alternate object at +04,
    // closes the body queue, and returns without opening any wheel queue.
    std::uint32_t alternateBody=0,alternateParts=0,auxObject=0;
    unsigned ExpectedGroups() const noexcept {return alternateBody?2u:3u;}
    bool OwnsObject(std::uint32_t object) const noexcept {
        const auto* profile=NativeModelProfileFor(model);
        const auto part=object&0xffffu;
        if(auxObject&&profile&&group&&opened==1&&!alternateBody&&object==auxObject)return true;
        if(alternateBody)return profile&&group&&opened==2&&
            (object==alternateBody||(part<32u&&(object&0xffff0000u)==profile->prefix&&
                (alternateParts&(std::uint32_t{1}<<part))!=0));
        return profile&&group&&opened>=1&&opened<=3&&part<32u&&
            (object&0xffff0000u)==profile->prefix&&
            (profile->parts[opened-1]&(std::uint32_t{1}<<part))!=0;
    }
    void Open(bool empty) noexcept {
        // A between-queue auxiliary burst must close before the next body
        // queue begins. Never match it against a later native entry.
        if(!StereoCurrent()||group||physicalDepth||opened!=closed||opened>=ExpectedGroups()||!empty||
            openRasterTicket||pendingAuxCount||pendingAuxEye!=2||outerRasterScopes)failed=true;
        group=true;++opened;
    }
    void Close(bool empty) noexcept {
        if(!StereoCurrent()||!group||physicalDepth||opened!=closed+1||!empty||
            openRasterTicket||pendingAuxCount||pendingAuxEye!=2||outerRasterScopes)failed=true;
        group=false;++closed;
    }
    // Called by the actual native queue begin/end hooks. The original
    // queue operation still runs even when a candidate stage is rejected.
    void NotifyFailedBoundary(bool before) noexcept {
        if(orderedStage&&failed&&stageBoundary)stageBoundary(stageContext,*this,before);
    }
    void OpenAtBoundary(bool empty) noexcept {
        if(orderedStage&&empty&&!failed&&
            (!stageBoundary||!stageBoundary(stageContext,*this,true)))failed=true;
        Open(empty);
        // A failed queue entry is a retirement notification only. The
        // production callback must never stage a failed receipt.
        NotifyFailedBoundary(true);
    }
    void CloseAtBoundary(bool empty) noexcept {
        Close(empty);
        // Even when Close rejected the stereo witness, notify the actual
        // candidate owner so an old private scene cannot remain publishable.
        if(orderedStage&&(!stageBoundary||!stageBoundary(stageContext,*this,false)))failed=true;
    }
    void EnterPhysical(bool owned) noexcept {
        if(!StereoCurrent()||!group||physicalDepth||!owned)failed=true;
        ++physicalDepth;++physicalEntries;
        if(physicalDepth==1){
            if(openRasterTicket||pendingAuxCount||pendingAuxEye!=2||outerRasterScopes)failed=true;
            entryOmitted[0]=omitted[0];entryOmitted[1]=omitted[1];
            entryAuxiliary[0]=auxiliary[0];entryAuxiliary[1]=auxiliary[1];
            entrySharedAuxiliary=sharedAuxiliary;
        }
    }
    void LeavePhysical() noexcept {
        if(!physicalDepth){failed=true;return;}
        --physicalDepth;
        if(!physicalDepth){
            // A missing physical replay is not proof of a culled entry.
            const auto l=omitted[0]-entryOmitted[0],r=omitted[1]-entryOmitted[1];
            const auto al=auxiliary[0]-entryAuxiliary[0],ar=auxiliary[1]-entryAuxiliary[1];
            // An owned entry may contain only proven native auxiliary
            // draws, but never an empty/unobserved or one-eye entry.
            if((!l&&!al&&sharedAuxiliary==entrySharedAuxiliary)||l!=r||al!=ar||openRasterTicket||pendingAuxCount||pendingAuxEye!=2||outerRasterScopes)failed=true;
        }
    }
    bool StockOnly() const noexcept {return group&&physicalDepth==1&&!failed&&StereoCurrent();}
    bool AuxiliaryGap() const noexcept {
        return orderedStage&&opaqueStaged&&!glassStaged&&!group&&!physicalDepth&&
            opened==closed&&opened>0&&opened<ExpectedGroups();
    }
    // Glass has finished, but the original native leaf can still issue
    // HUD/resolve work before returning. Close this last window at Finish.
    bool AuxiliaryTail() const noexcept {
        return orderedStage&&opaqueStaged&&glassStaged&&!group&&!physicalDepth&&opened==ExpectedGroups()&&closed==ExpectedGroups();
    }
    bool AuxiliaryOwner() const noexcept {return !failed&&StereoCurrent()&&(StockOnly()||AuxiliaryGap()||AuxiliaryTail());}
    bool Ready() const noexcept {
        return !failed&&StereoCurrent()&&!group&&!physicalDepth&&opened==ExpectedGroups()&&closed==ExpectedGroups()&&
            physicalEntries&&omitted[0]&&omitted[0]==omitted[1]&&
            auxiliary[0]==auxiliary[1]&&!openRasterTicket&&!pendingAuxCount&&pendingAuxEye==2&&!outerRasterScopes&&key.Same(key);
    }
};
inline thread_local NativeVehicleStockReplay* ActiveNativeVehicleStockReplay=nullptr;
inline std::atomic<bool> NativeVehicleModelEdgesReady{false},NativeVehiclePmtConsumerReady{false};
// The physical stock begin/end may synchronously invoke another owner.
// Never adopt that owner's receipt on return. The original queue runs
// exactly once, even when its optional private replacement has failed.
template<class Empty,class Stock,class Begun>
void ExecuteNativeQueueBegin(Empty&& empty,Stock&& stock,Begun&& begun) noexcept {
    auto* const owner=ActiveNativeVehicleStockReplay;
    if(owner){
        const bool isEmpty=empty();
        if(ActiveNativeVehicleStockReplay==owner)owner->OpenAtBoundary(isEmpty);
        else owner->failed=true;
    }
    stock();
    if(!owner)return;
    if(ActiveNativeVehicleStockReplay!=owner){owner->failed=true;return;}
    const bool mode=begun();
    if(ActiveNativeVehicleStockReplay!=owner){owner->failed=true;return;}
    if(!mode){owner->failed=true;owner->NotifyFailedBoundary(true);}
}
template<class Empty,class Stock>
void ExecuteNativeQueueEnd(Empty&& empty,Stock&& stock) noexcept {
    auto* const owner=ActiveNativeVehicleStockReplay;
    stock();
    if(!owner)return;
    if(ActiveNativeVehicleStockReplay!=owner){owner->failed=true;return;}
    const bool isEmpty=empty();
    if(ActiveNativeVehicleStockReplay!=owner){owner->failed=true;return;}
    owner->CloseAtBoundary(isEmpty);
}
struct ScopedNativeVehicleStockReplay {
    NativeVehicleStockReplay* previous;
    explicit ScopedNativeVehicleStockReplay(NativeVehicleStockReplay& r) noexcept:
        previous(ActiveNativeVehicleStockReplay) {
        if(previous){previous->failed=true;r.failed=true;}
        ActiveNativeVehicleStockReplay=&r;
    }
    ~ScopedNativeVehicleStockReplay(){ActiveNativeVehicleStockReplay=previous;}
    ScopedNativeVehicleStockReplay(const ScopedNativeVehicleStockReplay&)=delete;
    ScopedNativeVehicleStockReplay& operator=(const ScopedNativeVehicleStockReplay&)=delete;
};
struct ScopedNativeVehiclePhysical {
    NativeVehicleStockReplay* replay;
    explicit ScopedNativeVehiclePhysical(bool owned) noexcept:
        replay(ActiveNativeVehicleStockReplay&&ActiveNativeVehicleStockReplay->group?
            ActiveNativeVehicleStockReplay:nullptr) {
        // Native shadows and other legitimate draws between model groups
        // must be replayed in both scenes, not interpreted as failed body
        // ownership. Only a physical entry INSIDE a model group can omit.
        if(replay){
            replay->EnterPhysical(owned);
            if(ActiveNativeVehicleStockReplay==replay)replay->NotifyFailedBoundary(true);
        }
    }
    ~ScopedNativeVehiclePhysical(){
        if(replay){
            replay->LeavePhysical();
            if(ActiveNativeVehicleStockReplay==replay)replay->NotifyFailedBoundary(false);
        }
    }
    ScopedNativeVehiclePhysical(const ScopedNativeVehiclePhysical&)=delete;
    ScopedNativeVehiclePhysical& operator=(const ScopedNativeVehiclePhysical&)=delete;
};
} // namespace OutRunVR::DinoSidecar