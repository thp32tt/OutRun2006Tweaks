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
    unsigned probes=0,needles=3,gears=0;
    unsigned DashboardNeedleCoverage() const noexcept{return needles;}
    unsigned DashboardGearCoverage() const noexcept{return gears;}
    bool ReadyForCandidateSeed(int*,FerrariModelSlot,unsigned char){++probes;return ready;}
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
    allViews=true;Settings::VRExternalFerrariTestCarId.id=2;
    for(int cam=0;cam<=2;++cam)for(int lane=0;lane<8;++lane){
        Game::cam.cam_mode_34A=cam;Game::player.car_id_10=lane;
        for(int m:{2,17,0,29,-1,30}){ Game::player.car_kind_11=m;
            assert(R7NativeAssetsSeedReady(&d)==(m==2||m==17)); }
    }
    Game::player.car_kind_11=2;Game::cam.cam_mode_34A=3;assert(!R7NativeAssetsSeedReady(&d));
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
