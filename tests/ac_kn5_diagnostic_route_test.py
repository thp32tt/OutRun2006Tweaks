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
import sys

def exercise(label, body):
    with tempfile.TemporaryDirectory() as tmp:
        source = Path(tmp) / (label + '.cpp')
        source.write_text(body,encoding='utf-8')
        if sys.platform == 'win32':
            exe = Path(tmp) / (label + '.exe')
            subprocess.run(['cl.exe','/nologo','/std:c++17','/utf-8','/EHsc','/W4','/O2',
                            '/DWIN32_LEAN_AND_MEAN','/DNOMINMAX','/I'+str(game),'/I'+str(root/'src'),
                            str(source),'/Fe:'+str(exe)],cwd=tmp,check=True)
        else:
            exe = Path(tmp) / label
            subprocess.run(['g++','-std=c++17','-O2','-Wall','-Wextra','-Werror','-pedantic',
                            '-I',str(game),'-I',str(root/'src'),str(source),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True,cwd=tmp)

# Compile the shared presentation owner and native state IDs, not an invented
# mono/stereo policy. Only the game's pointers, hardware and hook APIs are fake.
abi = (root/'src/game.hpp').read_text(encoding='utf-8')
addrs = (root/'src/game_addrs.hpp').read_text(encoding='utf-8')
states = abi[abi.index('enum GameState\n'):abi.index('enum GameStage : int')]
present = addrs[addrs.index('inline bool is_vr_gameplay_presentation('):addrs.index('inline const char* StageNames[]')]
scene_globals = states + r'''
namespace Game {
GameState mode=STATE_GAME,*current_mode=&mode;
int progress=65,*game_start_progress_code=&progress;
''' + present + r'''
}
#include "ac_scene_owner.hpp"
#ifdef _WIN32
static_assert(sizeof(void*)==4,"run with vcvars32");
#endif
'''
game = root / 'src/vr/game'
gpu = (game / 'dino_external_d3d9.hpp').read_text(encoding='utf-8')
r7 = (root / 'src/vr/d3d9/stereo_renderer_r7.inc').read_text(encoding='utf-8')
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
publication=hook[hook.index('    static bool NativePublicationTicketCurrent('):hook.index('    static bool NativeReplacementTicketCurrent(')]
prepare=hook[hook.index('        const bool ac=OutRunVR::DinoSidecar::AcStereoMode();',hook.index('    static F50ExternalDrawTicket PrepareF50External(')):hook.index('        const unsigned char carId=OutRunVR::DinoSidecar::AcModel(')]
warm_gate=warmup[warmup.index('            if(std::strcmp(reason,'):warmup.index('                const auto carId=AcModel(')]
stage_input=gpu[gpu.index('struct ExternalVehicleStageInput {'):gpu.index('struct GpuDrawResult final')]
cpp = r'''
#include "external_car_dashboard.hpp"
#include "external_car_kn5_gauges.hpp"
#include "external_car_selection.hpp"
#include "ac_view_policy.hpp"
bool allViews=false;

#include <cassert>
#include <atomic>
#include <iostream>
using namespace OutRunVR::DinoSidecar;
enum class FerrariModelSlot {F50,GenericId};
using IDirect3DDevice9=int;
''' + scene_globals + r'''
namespace Game {
struct Player {unsigned char car_id_10=2;int car_kind_11=2;float field_1F8=120.f;unsigned dword20C=5000,cur_gear_208=0;
    unsigned flags_4=0x4000;float dwordE9C=1.f;unsigned short wordEA0=0;unsigned char gapEA2[2]{};
} player,other,*car=&player;
struct Camera {int cam_mode_34A=1;} cam,otherCamera,*view=&cam;
unsigned reads=0;
Player* pl_car(){++reads;return car;}
Camera* camera(){++reads;return view;}
}
namespace Settings {
bool VREnabled=true,VRStereo=true,VRQuestCockpitV2Enabled=true,VRExternalFerrariTest=true;
bool VRExternalFerrariNativeCallbackReplacement=true;
struct Legacy {bool value=false;operator bool()const{return value;}bool get()const{return value;}} VRF50ExternalModel;
struct Slot {int id=2;int get()const{return id;}} VRExternalFerrariTestCarId;
}

namespace OutRunVR::QuestCockpitV2 {
    bool effect=false;
    bool InSceneEffect(){return effect;}
    struct Trace {bool active=true;bool Active()const{return active;}} trace;
    Trace& NativeFrameTrace(){return trace;}
    std::atomic<bool> NativeOriginalHooksReady{true};
    std::atomic<std::uint64_t> NativeEpochCounter{31};
}
struct D3DMATRIX{float m[4][4]{};};
namespace OutRunVR::DinoSidecar {
    inline bool AcStereoMode() noexcept{return ::allViews;}
''' + stage_input + r'''
}
''' + publication + r'''
bool prep(Game::Player* player) {
    using namespace OutRunVR::QuestCockpitV2;
    const bool ticket=false;
''' + prepare + r'''
    return true;
}
bool warm(Game::Player* player,bool ac) {
    const char* reason="PRIVATE_SCENE_NOT_SEEDED_OR_REVOKED";
''' + warm_gate + r'''
        return true;
    }
    return false;
}
bool HostDirectTransportReady(){return true;}
bool IsGameDevice(int* d){return d!=nullptr;}
bool IsF50RetailCarId(unsigned id){return id==2||id==17;}
unsigned PresentEpoch=1;
struct Owner {
    bool kn5Body_=true,loaded_=true,glass=true,allowed=true,ready=true;
    Model cpu_{};
    Kn5Gauges::ManagerDials managerDials_{};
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
    // Static manager dials may fill only their own missing animation bits.
    // Check both R7 and the native ticket; neither may borrow an OVC overlay.
    Game::player.car_kind_11=0;
    for(bool managed:{false,true})for(unsigned fixed=0;fixed<4;++fixed)for(unsigned live=0;live<4;++live){
        bodyOwner.cpu_.acVisual=managed;bodyOwner.managerDials_.staticMask=fixed;
        bodyOwner.needles=live;
        const bool expected=(!fixed||managed)&&live==(DashboardBothNeedles^fixed);
        assert(R7NativeAssetsSeedReady(&d)==expected);
        admit(Ticket{SanitizeDashboardTelemetry(80,3000,2),&d,2});
        assert(rejected!=expected&&!included&&dashOwner.probes==0);
    }
    bodyOwner.cpu_.acVisual=false;bodyOwner.managerDials_={};bodyOwner.needles=DashboardBothNeedles;
    std::cout<<"AC_STATIC_DIAL_GATES_PASS 32 static/live combinations, seed and ticket, no overlay\n";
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
    // Exercise the production seed, stock warmup, prepare and publication
    // guards against every documented game state, including Theater states.
    using Phase=AcSceneWitness::Phase;
    unsigned live=0,denied=0,revoked=0;
    bodyOwner.kn5Body_=true;Game::player.car_kind_11=0;
    for(bool ac:{false,true})for(int cam:{0,1,2})for(int m=0;m<=0x24;++m){
        allViews=ac;Game::mode=static_cast<GameState>(m);
        Game::cam.cam_mode_34A=cam;Game::reads=0;
        const bool playable=m==STATE_GAME||(ac&&(m==STATE_START||m==STATE_GOAL));
        const bool allowed=playable&&(ac||cam==1);
        AcSceneWitness witness{};
        assert(R7NativeAssetsSeedReady(&d,&witness)==allowed);
        assert(prep(&Game::player)==playable);
        assert(warm(&Game::player,ac)==playable);
        ExternalVehicleStageInput in{};
        in.nativeFrame=31;in.slot=FerrariModelSlot::GenericId;in.player=reinterpret_cast<std::uintptr_t>(&Game::player);
        in.acScene=witness;in.acCamera=ac?cam:-1;in.carId=2;
        assert(NativePublicationTicketCurrent(in)==allowed);
        if(!playable)assert(!Game::reads);
        if(!allowed){++denied;continue;}
        if(!ac){assert(witness.Same({}));continue;}
        ++live;
        assert(witness.phase==(m==STATE_GAME?Phase::Race:m==STATE_START?Phase::Start:Phase::Goal));
        for(unsigned fault=0;fault<13;++fault){
            auto test=in;
            Game::otherCamera=Game::cam;
            Game::other=Game::player;
            switch(fault){
            case 0:Game::mode=m==STATE_GAME?STATE_GOAL:STATE_GAME;break;
            case 1:Game::view=&Game::otherCamera;break; // even with same mode
            case 2:Game::car=&Game::other;break;
            case 3:Game::player.car_kind_11=15;break; // same canonical slot
            case 4:Game::cam.cam_mode_34A=(cam+1)%3;break;
            case 5:Game::player.flags_4=0;break;
            case 6:Game::player.flags_4=0x8000;break;
            case 7:Game::player.flags_4=0xc000;break;
            case 8:test.acAlternate=true;break;
            case 9:OutRunVR::QuestCockpitV2::effect=true;break;
            case 10:test.nativeFrame=32;break;
            case 11:Settings::VRExternalFerrariTestCarId.id=7;break;
            case 12:Game::current_mode=nullptr;break;
            }
            assert(!NativePublicationTicketCurrent(test));++revoked;
            Game::current_mode=&Game::mode;Game::mode=static_cast<GameState>(m);Game::view=&Game::cam;Game::car=&Game::player;
            Game::cam.cam_mode_34A=cam;Game::player.flags_4=0x4000;Game::player.car_kind_11=0;
            OutRunVR::QuestCockpitV2::effect=false;Settings::VRExternalFerrariTestCarId.id=2;
            assert(NativePublicationTicketCurrent(in));
        }
        Game::player.flags_4=0x8000;
        in.acAlternate=true;
        assert(NativePublicationTicketCurrent(in)==(cam==1));
        for(unsigned fault=0;fault<4;++fault){
            if(!fault)Game::player.dwordE9C=.5f;
            if(fault==1)Game::player.wordEA0=1;
            if(fault>=2)Game::player.gapEA2[fault-2]=1;
            assert(!NativePublicationTicketCurrent(in));
            Game::player.dwordE9C=1.f;Game::player.wordEA0=0;Game::player.gapEA2[0]=Game::player.gapEA2[1]=0;
        }
        Game::player.flags_4=0x4000;in.acAlternate=false;
        if(m==STATE_START){
            for(int progress:{-1,0,64,66,100,999}){
                Game::progress=progress;Game::reads=0;
                if(progress==-1)Game::game_start_progress_code=nullptr;
                assert(!R7NativeAssetsSeedReady(&d)&&!warm(&Game::player,ac)&&!prep(&Game::player));
                assert(!NativePublicationTicketCurrent(in)&&!Game::reads);
                Game::game_start_progress_code=&Game::progress;
            }
            Game::progress=65;
        }
    }
    assert(live==9&&denied==212&&revoked==117);
    std::cout<<"AC_SCENE_NATIVE_GATES_PASS "<<live<<" AC scenes, "<<denied<<" excluded, "<<revoked<<" live revocations; START65 only, legacy GAME only\n";
    std::cout<<"AC_KN5_ACTUAL_PRESEED_AND_TICKET_PASS 30 retail IDs, no OVC, gears 0..7, stock guards intact\n";
}
'''
exercise('seed',cpp)
# Drive the production native-pair getter and per-Present latch together
# with the AC eye builder. Camera 1 has a Quest seat only in GAME, never
# in START/GOAL even if the renderer still holds a previous native pair.
renderer = (game/'outrun_renderer.cpp').read_text(encoding='utf-8')
seat = (game/'quest_cockpit_v2_seat.hpp').read_text(encoding='utf-8')
def span(src,start,end):
    begin=src.index(start)
    return src[begin:src.index(end,begin)]
seat_state=span(seat,'inline bool OriginalQuestGameCameraState(', 'inline bool OriginalQuestModeOneInput(')
getters=span(renderer,'    bool GetQuestNativeEyeInversePair(float outMatrices[2][16],',
             'std::uint64_t GetBeginSceneCallCount()')
pair_data=span(r7,'using QuestNativeEyePairMatrices =','bool FirstFixedFunctionWorldLogged')
latches=span(r7,'const QuestNativeEyePairMatrices* GetQuestNativeEyePairForPresent(', 'enum class EyeBuildResult')
math=span(r7,'bool MatrixFinite(const D3DMATRIX& matrix)','D3DMATRIX TransposeMatrix(')
math+=span(r7,'D3DMATRIX ProjectionFromFov(const D3DMATRIX& base','bool ReadProjection(')
math=math.replace('return IdentityMatrix(); const float inv','return IdentityMatrix();\n            const float inv')
# No D3D library required on Linux. Windows uses the SDK's D3DMATRIX.
if sys.platform!='win32':
    for i in range(4):
        for j in range(4):
            math=math.replace(f'._{i+1}{j+1}',f'.m[{i}][{j}]')
eye_fn=span(r7,'bool R7PrepareVehicleEyeTransforms(', 'bool R7VehicleStageAssetsReady(')
cpp = r'''
#include "external_car_dashboard.hpp"
#include "external_car_eye_transform_proof.hpp"
#include "ac_view_policy.hpp"
#include <cassert>
#include <cstring>
#include <iostream>
#ifdef _WIN32
#include <windows.h>
#include <d3d9.h>
#else
struct D3DMATRIX {float m[4][4]{};};
#endif
''' + scene_globals + r'''
namespace Game {
struct Camera {int cam_mode_34A=1;} cam;
Camera* camera(){return &cam;}
}
namespace OutRunVR {
struct SharedFov {float angleLeft=-.78f,angleRight=.81f,angleUp=.87f,angleDown=-.79f;};
namespace QuestCockpitV2 {
struct Seat {bool ready=true;bool Ready()const{return ready;}} NativeSeatCameraTick;
std::atomic<bool> NativeOriginalHooksReady{true};
''' + seat_state + r'''
}
}
namespace OutRunVR::DinoSidecar {
enum class FerrariModelSlot { F50, GenericId };
''' + stage_input + r'''
}
namespace OutRunVRRenderer {
std::uint32_t QuestNativeEyePoseSequence=8,LatchedPoseSequence=8;
bool QuestNativeEyesValid=true,LatchedHeadInverseValid=true;
D3DMATRIX LatchedHeadInverse{},QuestNativeEyeInverse[2]{};
''' + getters + r'''
}
namespace Settings {float VRWorldScale=1.2f,VRStereoDepth=.9f;}
struct Stereo {
    bool valid=true;
    std::uint32_t poseSequence=8;
    float eyeOrientation[2][4]{{0,.01f,0,1},{0,-.01f,0,1}};
    float eyeOffset[2][3]{{-.03f,.002f,0},{.03f,.001f,0}};
    OutRunVR::SharedFov eyeFov[2]{};
} FrameStereoMetadata;
std::uint64_t PresentEpoch=0;
''' + pair_data + math + latches + eye_fn + r'''
int main(){
    using namespace OutRunVRRenderer;
    using namespace OutRunVR::DinoSidecar;
    ExternalVehicleStageInput in{};
    in.world=in.centerProjection=in.centerView=IdentityMatrix();
    in.centerView.m[3][1]=1.25f;
    in.pose=8;in.player=10;in.slot=FerrariModelSlot::GenericId;in.carId=2;
    const float q[4]{0,.3f,0,.94f},t[3]{.15f,.3f,-.2f};
    LatchedHeadInverse=MatrixFromQuaternionTranslation(q,t,1.f);
    for(unsigned e=0;e<2;++e){
        QuestNativeEyeInverse[e]=IdentityMatrix();
        QuestNativeEyeInverse[e].m[3][0]=e?.07f:.02f;
        QuestNativeEyeInverse[e].m[3][1]=9.f;
    }
    D3DMATRIX v[2]{},p[2]{};
    auto build=[&](){return R7PrepareVehicleEyeTransforms(in,v,p);};
    unsigned world=0,seat=0,refused=0;
    for(auto state:{STATE_START,STATE_GAME,STATE_GOAL})for(int cam:{0,1,2}){
        Game::mode=state;Game::cam.cam_mode_34A=cam;
        in.acCamera=cam;in.acScene={VehicleScenePhase(true),10,12,cam,0};
        const bool native=cam==1&&state==STATE_GAME;
        ++PresentEpoch;
        assert((GetQuestNativeEyePairForPresent(8)!=nullptr)==native);
        assert(build());
        for(unsigned e=0;e<2;++e){
            const auto& s=FrameStereoMetadata;
            const auto eye=MatrixFromQuaternionTranslation(s.eyeOrientation[e],s.eyeOffset[e],
                Settings::VRWorldScale*Settings::VRStereoDepth);
            const auto expected=native?MultiplyMatrix(in.centerView,QuestNativeEyeInverse[e]):
                MultiplyMatrix(MultiplyMatrix(in.centerView,LatchedHeadInverse),InverseRigid(eye));
            const auto proj=ProjectionFromFov(in.centerProjection,s.eyeFov[e]);
            for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j){
                assert(std::fabs(v[e].m[i][j]-expected.m[i][j])<1.e-6f);
                assert(std::fabs(p[e].m[i][j]-proj.m[i][j])<1.e-6f);
            }
        }
        if(native)++seat;else ++world;
        // No seat/head for the selected route; do not silently switch bases.
        ++PresentEpoch;
        if(native)QuestNativeEyesValid=false;else LatchedHeadInverseValid=false;
        assert(!build());++refused;
        QuestNativeEyesValid=LatchedHeadInverseValid=true;
        ++PresentEpoch;LatchedPoseSequence=9;
        assert(!build());++refused;LatchedPoseSequence=8;
        if(state!=STATE_GAME){
            // GAME was resolved earlier in this same Present. Even if a
            // transition now has a head, it must not use the stale seat.
            ++PresentEpoch;Game::mode=STATE_GAME;Game::cam.cam_mode_34A=1;
            assert(GetQuestNativeEyePairForPresent(8));
            Game::mode=state;Game::cam.cam_mode_34A=cam;
            assert(!build());++refused;
            ++PresentEpoch;assert(build());
        }
    }
    in.acCamera=-1;in.acScene={};Game::cam.cam_mode_34A=1;
    for(auto state:{STATE_START,STATE_GAME,STATE_GOAL}){
        ++PresentEpoch;Game::mode=state;assert(build()==(state==STATE_GAME));
    }
    assert(world==8&&seat==1&&refused==24);
    std::cout<<"AC_SCENE_EYE_PRODUCER_PASS 8 world pairs, 1 GAME seat pair, 24 invalidated, legacy seat only\n";
}
'''
exercise('eye_owner',cpp)

# Exercise the production callback and 2D owner together, not just a lookup.
# Only the native scene, D3D resource and draw boundaries are stand-ins.
mono = (game / 'ac_mono_raster.hpp').read_text(encoding='utf-8')
generation = mono[mono.index('    bool Generation()'):mono.index('    bool Current()')]
entry = hook[hook.index('    static bool AcOwnerCurrent('):hook.index('        }else if(model!=static_cast<int>(player->car_kind_11)')]
assert 'AcMenuVariant(groups.model)' in mono[mono.index('if((partial||dirty)'):mono.index('gpu.QuarantineUnsafeFrame')]
cpp = r'''
#include "ac_view_policy.hpp"
#include "external_car_dashboard.hpp"
#include <cassert>
#include <iostream>
#include <string>
#ifndef _WIN32
#define __cdecl
#endif
''' + scene_globals + r'''
using namespace OutRunVR::DinoSidecar;
struct D3DMATRIX {float m[4][4]{};float _11=1,_22=1,_44=1;};
struct EVWORK_CAR {
    unsigned flags_4=0x4000;int car_kind_11=0,car_id_10=0;
    float dwordE9C=1.f;unsigned short wordEA0=0;unsigned char gapEA2[2]{};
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
    struct Camera {int cam_mode_34A=2;} cameraState,otherCamera;
    Camera* current=&cameraState;
    Camera* camera(){return current;}
    int layoutFault=0;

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
bool AcLayout(int model,const std::uint32_t*&){
    layoutModel=model;
    if(Game::layoutFault==1)Game::current=&Game::otherCamera;
    if(Game::layoutFault==2)Game::mode=Game::mode==STATE_GOAL?STATE_GAME:STATE_GOAL;
    return NativeModelProfileFor(model);
}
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
    bool AllowIsolatedCandidateSeed(std::uint64_t,bool preview){
        return preview==(Game::mode==STATE_SELECTOR);
    }
    unsigned CandidateResourceGeneration(int*,FerrariModelSlot,int id){return id==queried?11:0;}
    bool CandidateResourceCurrent(int*,FerrariModelSlot,int id,unsigned gen,std::uint64_t,bool preview){
        return preview==(Game::mode==STATE_SELECTOR)&&gen==11&&id==queried;
    }
} owner;
Owner& GlobalGpu(){return owner;}
namespace OutRunVR::DinoSidecar {
struct AcMonoRaster {
    AcMonoGroups groups{};
    AcSceneWitness scene{};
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
        Game::mode=preview?STATE_SELECTOR:STATE_GAME;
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
    Game::mode=STATE_GAME;
    Settings::VREnabled=false;Settings::VRExternalFerrariTestCarId.id=2;
    car.car_kind_11=0;queried=-1;
    OnNativeRaceModel(&car,15,0);assert(queried==-1&&detail=="MODEL_ARG_MISMATCH");
    OnNativeRaceModel(&other,0,0);assert(queried==-1);
    previewLive=false;OnAcPreview(&car,0,0,true,Original);assert(queried==-1&&outcome=="STOCK");
    for(bool vr:{false,true})for(int cam:{0,1,2})for(auto state:{STATE_START,STATE_GAME,STATE_GOAL,STATE_MENU}){
        Settings::VREnabled=vr;Game::cameraState.cam_mode_34A=cam;
        Game::mode=state;Game::progress=65;originalCalls=0;
        OnNativeRaceModel(&car,0,0);
        if(state==STATE_MENU)assert(outcome=="STOCK"&&originalCalls==1);
        else if(vr)assert(outcome=="ELIGIBLE"&&originalCalls==0&&
            detail==(state==STATE_START?"VR_START65":state==STATE_GOAL?"VR_GOAL":"VR_PLAYER"));
        else assert(outcome=="DRAWN"&&originalCalls==1);
        if(state==STATE_START){
            Game::progress=64;originalCalls=0;
            OnNativeRaceModel(&car,0,0);assert(outcome=="STOCK"&&originalCalls==1);
        }
    }
    // The actual 2D transaction must not acquire another owner between
    // the player callback and layout validation, even at the same mode.
    Settings::VREnabled=false;
    unsigned switches=0;
    for(auto state:{STATE_START,STATE_GAME,STATE_GOAL})for(int cam:{0,1,2})for(int fault:{1,2}){
        Game::progress=65;Game::mode=state;Game::layoutFault=fault;
        Game::cameraState.cam_mode_34A=Game::otherCamera.cam_mode_34A=cam;
        Game::current=&Game::cameraState;
        originalCalls=0;queried=-1;
        OnNativeRaceModel(&car,0,0);
        assert(originalCalls==1&&outcome=="STOCK"&&queried==-1);
        ++switches;
    }
    assert(switches==18);
    std::cout<<"AC_SCENE_MONO_REVOCATION_PASS "<<switches<<" camera/phase changes before asset access\n";
    Game::current=&Game::cameraState;Game::layoutFault=0;Game::mode=STATE_GAME;
    mutate=true;OnNativeRaceModel(&car,0,0);assert(outcome=="UNVERIFIED");
    std::cout<<"AC_C2C_NATIVE_CALLBACK_PASS "<<cases<<" mock 2D/VR entry + preview cases, exact variant and owner guards\n";
}
'''
exercise('callback',cpp)
