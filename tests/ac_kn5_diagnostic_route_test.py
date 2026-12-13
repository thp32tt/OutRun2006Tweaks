"""Assert that source identity is reported by the real stock fallback and staged paths."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
hook = (root / "src/hooks_graphics.cpp").read_text(encoding="utf-8")
warmup = hook.split('if(const char* reason=OutRunVRStereo::NativeVehicleReplacementBlockReason())', 1)[1]
warmup = warmup.split('auto ticket=PrepareF50External(player);', 1)[0]
failure = warmup.split('fallback("BODY_SIDECAR_FAILED",', 1)
assert len(failure) == 2 and 'body.SourceName()' in failure[1].split(';', 1)[0]
stats = hook.split('VR EXTERNAL ATOMIC NATIVE F50:', 1)[1].split('original=RETAINED', 1)
assert 'source={}' in stats[0] and 'GlobalGpu().SourceName()' in stats[1].split('timing&&', 1)[0]
print("AC_KN5_SOURCE_DIAGNOSTIC_ROUTE_PASS")

# The AC route must never select, warm, draw or derive permission from any
# separate OVC even when a previous race left one ready in memory.
import subprocess
import tempfile
game = root / 'src/vr/game'
gpu = (game / 'dino_external_d3d9.hpp').read_text()
r7 = (root / 'src/vr/d3d9/stereo_renderer_r7.inc').read_text()
seed = r7[r7.index("        bool R7NativeAssetsSeedReady("):r7.index("        R7CandidateSeedResult R7BeginExternalAtomicResourceTransaction(")]
assert 'body.UsesKn5Cockpit()' in seed, 'pre-seed still requires overlay for all cars'
assert seed.index('body.UsesKn5Cockpit()') < seed.index('dash.ReadyForCandidateSeed(')
assert 'if(!external.UsesKn5Cockpit())' in hook
assert '!OutRunVR::DinoSidecar::GlobalGpu().UsesKn5Cockpit()' in hook
assert warmup.index('if(body.UsesKn5Cockpit())') < warmup.index('dash.SelectSidecar(')
assert 'input.dashboard=ticket.dashboard;' in hook
assert 'speedKph={:.1f} rpm={:.0f} gear={} needleMask={} gearMask={}' in stats[0]
assert 'dashboardLatch.Capture(' in hook and 'ticket.nativeFrame,ticket.originalPlayer,player->field_1F8,' in hook
assert 'input.dashboard,0,input.nativeFrame,input.pose,0,&raster,' in r7
ticket = hook[hook.index('        const bool kn5Cockpit=GlobalGpu().UsesKn5Cockpit();'):hook.index('        ExternalVehicleStageInput input{};')]
policy = gpu[gpu.index('    bool UsesKn5Cockpit()'):gpu.index('    const char* LastLoadFailureName()')]
cpp = r'''
#include "external_car_dashboard.hpp"
#include "external_car_selection.hpp"
#include "ac_view_policy.hpp"
bool allViews=false;
bool AcStereoMode() noexcept{return allViews;}
#include <cassert>
#include <atomic>
#include <iostream>
using namespace OutRunVR::DinoSidecar;
enum class FerrariModelSlot {F50,GenericId};
using IDirect3DDevice9=int;
namespace Game {
enum GameState {STATE_GAME};
int mode=STATE_GAME,*current_mode=&mode;
struct Player {unsigned char car_id_10=2;int car_kind_11=2;float field_1F8=120.f;unsigned dword20C=5000,cur_gear_208=0;} player;
struct Camera {int cam_mode_34A=1;} cam;
Player* pl_car(){return &player;}
Camera* camera(){return &cam;}
}
using Game::GameState;
namespace Settings {
bool VREnabled=true,VRStereo=true,VRQuestCockpitV2Enabled=true,VRF50ExternalModel=false,VRExternalFerrariTest=true;
struct Slot {int id=2;int get()const{return id;}} VRExternalFerrariTestCarId;
}

bool HostDirectTransportReady(){return true;}
bool IsGameDevice(int* d){return d!=nullptr;}
bool IsF50RetailCarId(unsigned id){return id==2||id==17;}
unsigned PresentEpoch=1;
struct Owner {
    bool kn5Body_=true,loaded_=true,glass=true,allowed=true,ready=true;
    unsigned probes=0,needles=3,gears=0,lastAsset=255;
    unsigned DashboardNeedleCoverage() const noexcept{return needles;}
    unsigned DashboardGearCoverage() const noexcept{return gears;}
    bool ReadyForCandidateSeed(int*,FerrariModelSlot,unsigned char id){++probes;lastAsset=id;return ready;}
    bool AllowIsolatedCandidateSeed(unsigned){++probes;return allowed;}
    bool HasGlassMeshes()const{return glass;}
''' + policy + r'''
} bodyOwner,dashOwner;
Owner& GlobalGpu(){return bodyOwner;}
Owner& GlobalDashboardGpu(){return dashOwner;}
''' + seed + r'''
struct Ticket {DashboardTelemetry dashboard;int* device;unsigned char carId;};
bool rejected=false;
void fallback(const char*,const char*,const char*){rejected=true;}
bool included=false;
void admit(const Ticket& ticket) {
    rejected=false;
    auto& overlay=GlobalDashboardGpu();
''' + ticket + r'''
    included=includeDashboard;
}
int main(){
    NativeVehicleModelEdgesReady=true;NativeVehiclePmtConsumerReady=true;
    int d=1;dashOwner.gears=255;dashOwner.kn5Body_=false;
    for(unsigned id=0;id<30u;++id){
        Game::player.car_id_10=static_cast<unsigned char>(id);
        auto& selected=Settings::VRExternalFerrariTestCarId.id;
        selected=CanonicalFerrariExternalCarId(Game::player.car_id_10);
        assert(R7NativeAssetsSeedReady(&d));
        admit(Ticket{SanitizeDashboardTelemetry(80,3000,2),&d,Game::player.car_id_10});
        assert(!rejected&&!included&&dashOwner.probes==0);
        selected=selected==2?7:2;
        assert(!R7NativeAssetsSeedReady(&d));
    }
    Game::player.car_id_10=2;
    Settings::VRExternalFerrariTestCarId.id=2;
    for(unsigned gear=0;gear<=7;++gear){
        Game::player.cur_gear_208=gear;
        Ticket t{SanitizeDashboardTelemetry(120,5000,gear),&d,2};
        assert(R7NativeAssetsSeedReady(&d));
        admit(t);assert(!rejected&&!included&&dashOwner.probes==0);
        bodyOwner.needles=1;assert(!R7NativeAssetsSeedReady(&d));admit(t);assert(rejected);
        bodyOwner.needles=3;bodyOwner.gears=1u<<gear;
        assert(R7NativeAssetsSeedReady(&d));admit(t);assert(!rejected&&!included&&dashOwner.probes==0);
        bodyOwner.gears=0;
    }
    allViews=true;
    // Exercise the real stereo seed function with the physical kind, not
    // the UI label. The GPU must see a menu variant, never a PMT model.
    for(int cam=0;cam<=2;++cam)for(int lane=0;lane<8;++lane){
        Game::cam.cam_mode_34A=cam;Game::player.car_id_10=lane;
        for(int selected:{2,0,7,12,28}){
            Settings::VRExternalFerrariTestCarId.id=selected;
            for(int m:{0,15,1,16,2,17,13,28,27,29,-1,30}){
                Game::player.car_kind_11=m;bodyOwner.lastAsset=255;
                const int menu=m==0?2:m==15?17:m==1?0:m==16?15:m==2?7:m==17?22:
                               m==13?12:m==28?27:m==27?28:m==29?20:255;
                const bool allowed=menu!=255&&(menu==28?28:menu%15)==selected;
                assert(R7NativeAssetsSeedReady(&d)==allowed);
                assert(bodyOwner.lastAsset==unsigned(allowed?menu:255));
            }
        }
    }
    Settings::VRExternalFerrariTestCarId.id=2;
    Game::player.car_kind_11=0;Game::cam.cam_mode_34A=3;assert(!R7NativeAssetsSeedReady(&d));
    Game::cam.cam_mode_34A=1;Game::player.car_id_10=2;allViews=false;
    Game::player.field_1F8=NAN;assert(!R7NativeAssetsSeedReady(&d));
    Game::player.field_1F8=10;
    bodyOwner.allowed=false;assert(!R7NativeAssetsSeedReady(&d));
    bodyOwner.allowed=true;bodyOwner.glass=false;assert(!R7NativeAssetsSeedReady(&d));
    bodyOwner.glass=true;assert(dashOwner.probes==0);
    bodyOwner.kn5Body_=false;dashOwner.ready=false;assert(!R7NativeAssetsSeedReady(&d));
    dashOwner.ready=true;assert(R7NativeAssetsSeedReady(&d));
    admit(Ticket{SanitizeDashboardTelemetry(10,500,7),&d,2});assert(!rejected&&included);
    std::cout<<"AC_KN5_ACTUAL_PRESEED_AND_TICKET_PASS 30 retail IDs, no OVC, gears 0..7, stock guards intact\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    source = Path(tmp) / 'seed.cpp'
    exe = Path(tmp) / 'seed'
    source.write_text(cpp)
    subprocess.run(['g++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-pedantic',
                    '-I', str(game), str(source), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
# Exercise the production callback and 2D owner together, not just a lookup.
# Only the native scene, D3D resource and draw boundaries are stand-ins.
mono = (game / 'ac_mono_raster.hpp').read_text()
generation = mono[mono.index('    bool Generation()'):mono.index('    bool Current()')]
entry = hook[hook.index('    static bool AcOwnerCurrent('):hook.index('        }else if(model!=static_cast<int>(player->car_kind_11)')]
assert 'AcMenuVariant(groups.model)' in mono[mono.index('if((partial||dirty)'):mono.index('gpu.QuarantineUnsafeFrame')]
cpp = r'''
#include "ac_view_policy.hpp"
#include "external_car_dashboard.hpp"
#include <cassert>
#include <iostream>
#include <string>
#define __cdecl
using namespace OutRunVR::DinoSidecar;
struct D3DMATRIX {float m[4][4]{};float _11=1,_22=1,_44=1;};
struct EVWORK_CAR {
    unsigned flags_4=0x4000;int car_kind_11=0,car_id_10=0;
    D3DMATRIX matrix_F0,matrix_B0;
    float field_1F8=25;unsigned dword20C=1000,cur_gear_208=1;
} car,other;
EVWORK_CAR* NativeModelPlayer=&car;
enum class FerrariModelSlot { GenericId };
int device=1,actual=-1,originalCalls=0,layoutModel=-1,queried=-1;
bool previewLive=true,mutate=false;
std::string outcome,detail;
void Original(EVWORK_CAR*,int,int);
namespace Module {
    template<class T>T fn_ptr(unsigned){return Original;}
    template<class T>const T* exe_ptr(unsigned){static const D3DMATRIX matrix{};return &matrix;}
}
namespace Game {
    int* D3DDevice(){return &device;}
    EVWORK_CAR* pl_car(){return &car;}
    struct Camera {int cam_mode_34A=2;} cameraState;
    Camera* camera(){return &cameraState;}
    bool is_vr_gameplay_presentation(){return false;}
}
namespace Settings {
    bool VREnabled=false,VRExternalFerrariTest=true;
    struct Slot {int id=2;int get(){return id;}} VRExternalFerrariTestCarId;
}
namespace OutRunVR::QuestCockpitV2 {
    struct Frame {bool Active(){return true;}unsigned ActiveEpoch(){return 31;}} frame;
    Frame& NativeFrameTrace(){return frame;}
    bool InSceneEffect(){return false;}
}
namespace OutRunVR::AcPreview {
    bool Current(EVWORK_CAR* p,int model,bool){return previewLive&&p==&car&&p->car_kind_11==model;}
}
namespace OutRunVR::State::StateBlockTracker {bool Recording(){return false;}}
namespace OutRunVRStereo {void RetireRepeatedNativeVehicle(std::uintptr_t){}}
namespace QuestCockpitGlassLive {bool Memory(const void*,unsigned){return true;}}
bool AcEnabled(){return Settings::VRExternalFerrariTest;}
bool AcDesktopMode(){return !Settings::VREnabled;}
AcMode AcLaunchMode(){return AcDesktopMode()?AcMode::Desktop:AcMode::Stereo;}
bool AcSteadyAlternate(EVWORK_CAR*,int){return false;}
bool AcLayout(int model,const std::uint32_t*&){layoutModel=model;return NativeModelProfileFor(model);}
bool MainBackbufferActive(int*){return true;}
bool IsPlayableCarGameplay(){return true;}
bool NativeModelQueueEmpty(){return true;}
void AcEvent(int,int,const char* result,const char* reason){outcome=result;detail=reason;}
struct Filter {void Reset(){} void Apply(D3DMATRIX&,std::uint64_t,std::uintptr_t,float,bool){}} filter;
Filter& GlobalF50PoseFilter(){return filter;}
struct Owner {
    bool SelectSidecar(FerrariModelSlot,int id){queried=id;return true;}
    bool PrepareManagedMono(int*,int id,float&){return id==queried;}
    const char* PreparationName(){return "READY";}
    const char* LastLoadFailureName(){return "UNEXPECTED";}
    bool HasGlassMeshes(){return true;}
    bool Kn5DashboardReady(DashboardTelemetry){return true;}
    bool AllowIsolatedCandidateSeed(std::uint64_t){return true;}
    unsigned CandidateResourceGeneration(int*,FerrariModelSlot,int id){return id==queried?11:0;}
    bool CandidateResourceCurrent(int*,FerrariModelSlot,int id,unsigned gen,std::uint64_t){return gen==11&&id==queried;}
} owner;
Owner& GlobalGpu(){return owner;}
namespace OutRunVR::DinoSidecar {
struct AcMonoRaster {
    AcMonoGroups groups{};
    int *device=nullptr,camera=-1;
    std::uintptr_t owner=0;
    bool (*sourceCurrent)(const AcMonoRaster&) noexcept=nullptr;
    std::uint64_t epoch=0,generation=0;
    D3DMATRIX view,projection,world;
    DashboardTelemetry sample{};
    bool preview=false,dirty=false,partial=false;
''' + generation + r'''
    bool Current(){return sourceCurrent(*this)&&Generation();}
    bool Capture(){return Current();}
};
AcMonoRaster* ActiveAcMonoRaster=nullptr;
struct ScopedAcMono {
    explicit ScopedAcMono(AcMonoRaster& tx){ActiveAcMonoRaster=&tx;}
    ~ScopedAcMono(){ActiveAcMonoRaster=nullptr;}
};
}
void Original(EVWORK_CAR* p,int model,int){
    ++originalCalls;actual=model;
    if(auto* tx=ActiveAcMonoRaster){
        auto& g=tx->groups;
        assert(g.model==model&&tx->Current());
        if(mutate){p->car_kind_11+=15;assert(!tx->Current());return;}
        for(unsigned i=0;i<g.Expected();++i){
            g.Begin(true);g.Started(true);
            const auto* profile=NativeModelProfileFor(model);
            bool found=false;
            for(unsigned part=0;part<32;++part)if(g.Owns(profile->prefix|part)){
                found=g.Admit(true,tx->Current(),[](){return true;});break;
            }
            assert(found);g.End(true);
        }
    }
}
''' + entry + r'''
        }
    }
int main(){
    AcDesktopResetCovered=true;NativeVehicleModelEdgesReady=true;NativeVehiclePmtConsumerReady=true;
    unsigned cases=0;
    for(bool vr:{false,true})for(bool preview:{false,true})for(int camera:{0,1,2})for(int lane:{0,2,7})
    for(int selected:{0,2,7,12,28})for(int m:{0,15,1,16,2,17,27,28}){
        Settings::VREnabled=vr;Settings::VRExternalFerrariTestCarId.id=selected;
        car.car_kind_11=m;car.car_id_10=lane;Game::cameraState.cam_mode_34A=camera;
        const int menu=m==0?2:m==15?17:m==1?0:m==16?15:m==2?7:m==17?22:m==27?28:27;
        const bool allowed=(menu==28?28:menu%15)==selected;
        queried=actual=layoutModel=-1;originalCalls=0;outcome.clear();detail.clear();
        if(preview)OnAcPreview(&car,m,0,true,Original);else OnNativeRaceModel(&car,m,0);
        if(!allowed){
            assert(outcome=="STOCK"&&queried==-1&&layoutModel==-1);
            assert(originalCalls==1&&actual==m);
            if(!preview)assert(detail=="SELECTED_SLOT_MISMATCH");
        }else if(vr&&!preview){
            assert(outcome=="ELIGIBLE"&&queried==-1&&originalCalls==0);
        }else{
            assert(outcome=="DRAWN"&&layoutModel==m&&queried==menu);
            assert(originalCalls==1&&actual==m);
        }
        ++cases;
    }
    Settings::VREnabled=false;Settings::VRExternalFerrariTestCarId.id=2;
    car.car_kind_11=0;queried=-1;
    OnNativeRaceModel(&car,15,0);assert(queried==-1&&detail=="MODEL_ARG_MISMATCH");
    OnNativeRaceModel(&other,0,0);assert(queried==-1);
    previewLive=false;OnAcPreview(&car,0,0,true,Original);assert(queried==-1&&outcome=="STOCK");
    mutate=true;OnNativeRaceModel(&car,0,0);assert(outcome=="UNVERIFIED");
    std::cout<<"AC_C2C_NATIVE_CALLBACK_PASS "<<cases<<" mock 2D/VR entry + preview cases, exact variant and owner guards\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    source = Path(tmp) / 'callback.cpp'
    exe = Path(tmp) / 'callback'
    source.write_text(cpp)
    subprocess.run(['g++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-pedantic',
                    '-I', str(game), '-I', str(root/'src'), str(source), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
