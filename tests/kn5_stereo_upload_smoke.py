"""Actual worker -> EnsureGpu (staging levels/mesh) -> DrawNativeScene, using in-memory D3D9."""
from pathlib import Path
import re, subprocess, tempfile, sys
root=Path(__file__).resolve().parents[1]
game=(Path(sys.argv[1]) if len(sys.argv)>1 else root)/"src/vr/game"
gpu=(game/"dino_external_d3d9.hpp").read_text()
def between(s,a,b): return s[s.index(a):s.index(b,s.index(a))]
tests=game.parents[2]/'tests'
draw=(tests/'r7_external_vehicle_stage_transport_test.py').read_text().split('# Execute the entire real DrawNativeScene')[1].split("'''")
worker=(tests/'external_car_kn5_worker_test.py').read_text().split('test = r')[1].split("'''")
asset=(game.parents[2]/'tests/external_car_kn5_test.cpp').read_text()
fixture=between(asset,"namespace {","unsigned checks=0;")+"}\n"
shader=(game/"dino_external_pbr_shader.hpp").read_text()
pbr=shader[shader.index("    template<class Current>\n    HRESULT SetWorldGuarded("):shader.rindex("\n};")]
# Include the real owner from the managed path contract through the entire draw member.
owner=between(gpu,"template<std::size_t N>\ninline const wchar_t* Kn5LaunchValue","\ninline GpuOwner& GlobalGpu()")
owner=owner.replace(between(owner,"    static bool ReadFile(","    template<class Current>"),worker[5][worker[5].index("    static bool ReadFile("):])
owner=owner.replace(between(owner,"    bool BuildSidecarPath(","    bool EnsureLoaded()"),between(worker[5],"    bool BuildSidecarPath(","    static bool ReadFile("))
owner=owner.replace(between(owner,"    bool Installed()","    bool SafeFloorLift("),"")
names=sorted(set(re.findall(r"\bD3D(?:RS_|TS_|ZB_|CMP_|BLENDOP_|BLEND_|COLORWRITEENABLE_|VBF_|FILL_|CULL_|SAMP_|TADDRESS_|TEXF_|TSS_|TA_|TOP_|TTFF_|FVF_|SBT_|PT_|FMT_|POOL_|USAGE_)\w+",owner+pbr))|{'D3DFMT_DXT3'})
enums="enum : unsigned { "+",".join(f"{name}={i+1}" for i,name in enumerate(names))+" };"
mock=draw[3].replace("struct Resource {unsigned refs=0,id=0;void Release(){assert(refs);--refs;}};",r"""
using D3DFORMAT=unsigned;
constexpr HRESULT E_OUTOFMEMORY=-2,D3DERR_OUTOFVIDEOMEMORY=-3;
namespace OutRunVR::AcDebug {
 static std::string allocation,when;
 static int car=-1;
 inline void Fallback(const char* reason,const char* stage,const char* source,int id) {
  assert(std::string(source)=="KN5");allocation=reason;when=stage;car=id;
 }
}
struct D3DLOCKED_RECT {int Pitch=0;void* pBits=nullptr;};
struct Resource {
 unsigned refs=0,id=0,format=0;std::vector<std::uint8_t> buf{};std::vector<std::vector<std::uint8_t>> levels{};
 std::vector<int> pitch{};bool locked=false;
 void Release(){assert(refs&&!locked);--refs;}
 int Lock(unsigned off,unsigned bytes,void** data,unsigned){assert(!locked&&off==0&&bytes==buf.size());*data=buf.data();locked=true;return S_OK;}
 int Unlock(){assert(locked);locked=false;return S_OK;}
 int LockRect(unsigned i,D3DLOCKED_RECT* dest,void*,unsigned){assert(!locked);*dest={pitch.at(i),levels.at(i).data()};locked=true;return S_OK;}
 int UnlockRect(unsigned){return Unlock();}
};
""").replace(' Physical p{};Resource fvfDecl',r"""
 bool shaderFail=false;
 HRESULT allocationFailure=E_FAIL,updateFailure=S_OK;
 Resource shaderVS{0,501},shaderPS{0,502};
 unsigned shaderAttempts=0,allocations=0,failAt=0,blocksUpdated=0;
 std::array<Resource,256> staged{};
 int make(Resource** r){
  assert(*r==nullptr);if(++allocations==failAt)return allocationFailure;
  *r=&staged.at(allocations);(*r)->refs=1;(*r)->id=allocations;return S_OK;
 }
 int CreateTexture(unsigned w,unsigned h,unsigned mips,unsigned,D3DFORMAT fmt,unsigned,Resource** r,void*){
  // D3D9 requires a 4x4 block-aligned top level for DXTn CreateTexture.
  if(fmt!=D3DFMT_A8R8G8B8&&((w|h)&3u)){
   std::cerr<<"STRICT_D3D9_REJECTED_DXT_TOP "<<w<<"x"<<h<<" fmt="<<fmt<<"\n";
   return E_FAIL;
  }
  if(const auto hr=make(r);FAILED(hr))return hr;
  auto& t=**r;t.format=fmt;
  for(unsigned i=0;i<mips;++i){
   const int row=fmt==D3DFMT_A8R8G8B8?4*w:((w+3)/4)*(fmt==D3DFMT_DXT1?8:16);
   const int rows=fmt==D3DFMT_A8R8G8B8?h:(h+3)/4;
   t.pitch.push_back(row+8);t.levels.emplace_back((row+8)*rows,0xdd);
   w=std::max(1u,w/2);h=std::max(1u,h/2);
  }return S_OK;
 }
 int UpdateTexture(Resource* a,Resource* b){
  assert(a->format==b->format&&!a->locked&&a->levels.size()==b->levels.size());
  if(FAILED(updateFailure))return updateFailure;
  b->levels=a->levels;++blocksUpdated;return S_OK;
 }
 int CreateVertexBuffer(unsigned bytes,unsigned,unsigned,unsigned,Resource** r,void*){
  if(const auto hr=make(r);FAILED(hr))return hr;
  (*r)->buf.resize(bytes);return S_OK;
 }
 int CreateIndexBuffer(unsigned bytes,unsigned,unsigned fmt,unsigned,Resource** r,void*){
  assert(fmt==D3DFMT_INDEX16);return CreateVertexBuffer(bytes,0,0,0,r,nullptr);
 }
 Physical p{};Resource fvfDecl""")
# R7's older OVC device has only three texture stages and two pixel registers.
# Allocate the AC hardware slots also, including sentinels above the owned range.
mock=mock.replace("std::array<Resource*,3> tex", "std::array<Resource*,4> tex").replace(
    "std::array<std::array<DWORD,128>,3> sample","std::array<std::array<DWORD,128>,4> sample").replace(
    "std::array<float,8> pc", "std::array<float,32> pc")
mock+=r"""
 enum class Preparation {Pending,Ready,Failed};
 void Release(){
  if(vs_)vs_->Release();
  if(ps_)ps_->Release();
  vs_=ps_=nullptr;
 }
 static void Prewarm(bool ac=false){assert(ac);}
 Preparation Ensure(IDirect3DDevice9* d,bool ac=false){
  assert(ac&&!vs_&&!ps_);++d->shaderAttempts;
  if(d->shaderFail)return Preparation::Failed;
  vs_=&d->shaderVS;ps_=&d->shaderPS;++vs_->refs;++ps_->refs;
  return Preparation::Ready;
 }
"""+pbr+draw[5]+r"""
bool fixedProbe=true;
bool FixedFunctionExternalStereoProbeActive(){return fixedProbe;}
"""
src=draw[1]+worker[1]+'\n#include "external_car_mesh_upload.hpp"\n'+fixture+enums+mock+owner+"\n}\n"+r"""
struct Capture {
 IDirect3DDevice9* d;GpuOwner* owner;unsigned eye,gear,paintFormat;std::uint64_t gen;
 unsigned paint=0,glass=0,ink=0,animated=0;bool failRight=false;std::vector<D3DMATRIX> transforms{};
 bool active(){return owner->CandidateResourceCurrent(d,FerrariModelSlot::GenericId,17,gen,9);}
 IsolatedEyeRaster raster(){
  return {this,[](void* x) noexcept {return static_cast<Capture*>(x)->active();},
               [](void* x) noexcept {return static_cast<Capture*>(x)->active();},
    [](void* x,UINT v,UINT n,void* mat,IsolatedEyeRaster::MaterialCheck check) noexcept -> HRESULT {
     auto& c=*static_cast<Capture*>(x);auto& p=c.d->p;
     assert(c.active()&&check&&check(mat)&&!p.vs&&!p.ps&&p.vb&&p.ib&&p.tex[0]);
     assert(p.vb->buf.size()==sizeof(Vertex)*v&&p.ib->buf.size()==n*3u*2u);
     for(unsigned i=0;i<n*3u;++i)assert(U16(p.ib->buf.data()+i*2)<v);
     assert(p.matrix[D3DTS_VIEW].m[3][0]==(c.eye?.032f:-.032f));
     const auto w=p.matrix[D3DTS_WORLD];c.transforms.push_back(w);
     auto& t=*p.tex[0];auto& bytes=t.levels[0];
     const bool transparent=p.raster[D3DRS_ALPHABLENDENABLE]==TRUE;
     assert(p.raster[D3DRS_ZWRITEENABLE]==(transparent?FALSE:TRUE));
     assert(p.raster[D3DRS_SRCBLEND]==D3DBLEND_SRCALPHA&&p.raster[D3DRS_DESTBLEND]==D3DBLEND_INVSRCALPHA);
     if(transparent){assert(t.format==D3DFMT_A8R8G8B8&&bytes[3]==10&&v==3&&n==1);++c.glass;}
     else if(t.format==D3DFMT_A8R8G8B8){
      assert(U32(bytes.data())==0xffff8018u);
      unsigned dots=0;for(auto row:Kn5GearDetail::Pixels[c.gear])for(int i=0;i<3;++i)dots+=(row>>i)&1;
      assert(n==2*dots);++c.ink;
     }else{
      assert(t.format==c.paintFormat&&n==1&&v==3);
      if(t.format==D3DFMT_DXT1)assert(bytes[0]==0x55&&bytes[8]==0xdd);
      else{
       assert(t.levels.size()==4);
       unsigned counter=1;for(unsigned i=0;i<4;++i)for(unsigned row=0;row<(i?1u:2u);++row){
        const unsigned end=i?16u:32u;
        for(unsigned j=0;j<end;++j)assert(t.levels[i][t.pitch[i]*row+j]==counter++);
        assert(t.levels[i][t.pitch[i]*row+end]==0xdd);
       }
       assert(counter==113);
      }
      ++c.paint;if(w.m[0][1]!=0.f)++c.animated;
     }
     return c.failRight&&c.eye&&transparent?E_FAIL:S_OK;
    }};
 }
};
void managedSmoke();
namespace TestCar { void run(); }
int main(int argc,char** argv){
 assert(argc==2);game=argv[1];
 // The explicit F50 (no manager slot/car) remains the fixed-function control.
 auto dir=game/"ExternalCars"/"AssettoCorsa"/"F50"/"MyCar";fs::create_directories(dir/"data");
 selectedSlot=selectedCar=selectedSkin=nullptr;mode=L"1";
 unsigned cases=0,pairs=0;
 for(unsigned version:{5u,6u})for(bool digital:{false,true})for(bool dxt3:{false,DXT3_PRESENT}){
  GaugeFixture g(version);
  DXT3_REWRITE
  std::ofstream(dir/"data"/"analog_instruments.ini")<<g.analog;
  std::ofstream(dir/"data"/"digital_instruments.ini")<<(digital?g.digital:"");
  std::ofstream(dir/"MyCar.kn5",std::ios::binary).write(reinterpret_cast<const char*>(g.b.data()),g.b.size());
  for(unsigned fail:{0u,1u,2u,7u,8u}){
   IDirect3DDevice9 d;Resource stock{0,200};d.p.vb=d.p.ib=d.p.vs=d.p.ps=d.p.decl=&stock;
   d.p.tex={&stock,nullptr,&stock};d.p.freq={3,4};const auto before=d.p;
   auto slot=FerrariModelSlot::GenericId;
   {GpuOwner body;assert(body.SelectSidecar(slot,17)&&body.SelectionMatches(slot,2));
    float lift=0;reads=0;
    assert(!body.SafeFloorLift(0,lift));
    for(int n=0;n<5000&&!body.SafeFloorLift(0,lift);++n)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    assert(body.Loaded()&&lift==.035f&&body.UsesKn5Cockpit()&&reads==1);
    d.failAt=fail;
    auto upload=[&](){
     for(unsigned step=0;step<40;++step){
      const bool ok=body.EnsureResources(&d);
      assert(body.ReadyForCandidateSeed(&d,slot,17)==ok);
      if(ok)return true;
     }return false;
    };
    if(fail){
      assert(!upload()&&d.allocations==fail&&std::string(body.PreparationName())=="FAILED");
      assert(OutRunVR::AcDebug::stage=="GPU_FAILED"&&OutRunVR::AcDebug::detail==body.LastLoadFailureName());
      assert(std::string(body.LastLoadFailureName())==(fail<=2?"ALBEDO_DDS_UPLOAD_FAILED":"GPU_MESH_ALLOCATION_FAILED"));
      for(auto& r:d.staged)assert(!r.refs&&!r.locked);
      body.OnDeviceReset();
    }
    assert(upload()&&body.HasGlassMeshes()&&body.AllowIsolatedCandidateSeed(9));
    assert(OutRunVR::AcDebug::stage=="GPU_READY"&&OutRunVR::AcDebug::detail==body.MaterialModeName());
    assert(std::string(body.MaterialModeName())=="FIXED_FN_ALBEDO_ONLY");
    auto gen=body.CandidateResourceGeneration(&d,slot,17);assert(gen);
    for(unsigned gear=0;gear<=8;++gear){
     auto displayed=gear%8;auto telemetry=SanitizeDashboardTelemetry(112.5f,3100,displayed);
     assert(body.Kn5DashboardReady(telemetry));
     Capture a{&d,&body,0,displayed,dxt3?D3DFMT_DXT3:D3DFMT_DXT1,gen},b=a;
     b.eye=1;b.failRight=gear==8;
     for(auto phase:{IsolatedMeshPass::OpaqueOnly,IsolatedMeshPass::GlassOnly})for(auto* c:{&a,&b}){
      D3DMATRIX world{},view{},proj{};
      for(unsigned i=0;i<4;++i)world.m[i][i]=view.m[i][i]=proj.m[i][i]=1;
      world.m[3][1]=lift;view.m[3][0]=c->eye?.032f:-.032f;proj.m[2][3]=-1.f;
      auto raster=c->raster();
      auto result=body.DrawNativeScene(&d,world,view,proj,telemetry,0,12,7,0,&raster,phase);
      const bool expected=!(b.failRight&&c==&b&&phase==IsolatedMeshPass::GlassOnly);
      assert(result.isolatedEyeComplete==expected&&result.receipt.stateRestored&&!result.receipt.stateMayBeDirty&&before.Same(d.p));
      assert(!stock.refs&&!d.fvfDecl.refs);
     }
     for(auto* c:{&a,&b})assert(c->paint==3&&c->animated==2&&c->glass==1&&c->ink==digital);
     assert(a.transforms.size()==b.transforms.size()&&!memcmp(a.transforms.data(),b.transforms.data(),a.transforms.size()*sizeof(D3DMATRIX)));
     if(gear<8)++pairs;
    }
    assert(!body.AllowIsolatedCandidateSeed(10));
    body.OnDeviceReset();assert(!body.CandidateResourceCurrent(&d,slot,17,gen,9));
    for(auto& r:d.staged)assert(!r.refs&&!r.locked);
    assert(upload()&&reads==1&&body.AllowIsolatedCandidateSeed(10)&&body.CandidateResourceGeneration(&d,slot,17)!=gen);
   }
   for(auto& r:d.staged)assert(!r.refs&&!r.locked);
   ++cases;
  }
 }
 std::cout<<"KN5_ACTUAL_OWNER_UPLOAD_TO_DRAW_PASS "<<cases<<" scenarios, "<<pairs<<" mock stereo pairs, "<<cases<<" right glass vetoes, device reset reupload OK\n";
 managedSmoke();
 TestCar::run();
}
"""
# Compile the game's external lifetime block and real reset handler alongside
# the GPU owner. Scene ownership and publication are tested independently.
hook=(game.parents[1]/'hooks_graphics.cpp').read_text()
abi=(game.parents[1]/'game.hpp').read_text(encoding='utf-8-sig')
src+=between(abi,'enum GameState\n','enum GameStage : int')+r"""
#include "ac_view_policy.hpp"
namespace Game {
GameState mode=STATE_GAME,*current_mode=&mode;
IDirect3DDevice9* device=nullptr,**D3DDevice_ptr=&device;
IDirect3DDevice9* D3DDevice(){return *D3DDevice_ptr;}
}
namespace Settings {
bool VRF50ExternalModel=false,VRExternalFerrariTest=true,VREnabled=false;
bool VRExternalFerrariNativeCallbackReplacement=true;
struct Slot {int id=2;int get()const{return id;}} VRExternalFerrariTestCarId;
}
namespace OutRunVR::AcDebug {void Device(const char*){}}
namespace OutRunVR::DinoSidecar {
GpuOwner* activeBody=nullptr;
GpuOwner& GlobalGpu(){assert(activeBody);return *activeBody;}
GpuOwner& GlobalDashboardGpu(){static GpuOwner g(SidecarRole::DashboardOverlay);return g;}
struct Filter {unsigned resets=0;void Reset(){++resets;}};
Filter& GlobalF50PoseFilter(){static Filter f;return f;}
AcMode requested=AcMode::Off;
AcMode AcLaunchMode(){return requested;}
bool PbrExternalStereoProbeActive(){return true;}
"""+between(gpu,'inline bool AcStereoMode()', '} // OutRunVR::DinoSidecar')+r"""
}
struct Frame {
"""+between(hook,'    inline static thread_local bool F50GameplayResourceArmed=', '    static constexpr std::size_t SeatTableCount=')+between(hook,'    static bool AcEnabled()', '    static void AcEvent(')+r"""
    static void Enter(GameState state){
        Game::mode=state;
"""+between(hook,'        const bool externalGameplayNow=', '        // Camera control for the next tick')+r"""
    }
};
"""
src+=r"""
// Run the same child worker, checked texture staging, OVC-compatible owner and
// DrawNativeScene used by the manager. No real D3D device or HMD is involved.
// Inspect the actual rows on the default-pool stand-in, including level 1.
void maskedUpload(const Resource& t,bool alpha) {
 assert(t.format==D3DFMT_A8R8G8B8&&t.levels.size()==2);
 for(unsigned i=0;i<5;++i){
  const unsigned level=i==4?1:0;
  const auto* px=t.levels.at(level).data()+t.pitch.at(level)*((i%4)/2)+4*(i%2);
  assert(px[0]==30+i&&px[1]==20+i&&px[2]==10+i&&px[3]==(alpha?40+i:255));
 }
 assert(t.levels.at(0).at(8)==0xdd&&t.levels.at(1).at(4)==0xdd);
}
struct MaterialEye {
 IDirect3DDevice9& d;GpuOwner& owner;unsigned eye,gear;bool skin,digital;
 std::uint64_t generation;
 unsigned fault=0,verified=0,paint=0,pane=0,cutout=0,decal=0,ink=0,animated=0;
 std::vector<D3DMATRIX> worlds{};
 bool preview=false;
 bool live(){return owner.CandidateResourceCurrent(&d,FerrariModelSlot::GenericId,17,generation,9,preview);}
 HRESULT inspect(UINT v,UINT n,void* mat,IsolatedEyeRaster::MaterialCheck check) {
  assert(live()&&check&&check(mat));
  auto& p=d.p;
  // Model a caller changing physical state after original owner setup. None
  // of these right-eye changes may receive the final material witness.
  if(fault){
   switch(fault){
    case 1: p.tex[3]=&d.shaderPS;break;
    case 2: p.pc[20]+=.75f;break;
    case 3: p.sample[3][D3DSAMP_ADDRESSU]=0xbeef;break;
    case 4: return E_FAIL;
    case 5: p.raster[D3DRS_CULLMODE]=D3DCULL_NONE;break;
    default: assert(false);
   }
   assert(!check(mat));return E_FAIL;
  }
  assert(p.vs==&d.shaderVS&&p.ps==&d.shaderPS);
  assert(p.vb&&p.ib&&p.tex[0]&&p.vb->buf.size()==v*sizeof(Vertex)&&p.ib->buf.size()==n*3u*2u);
  for(unsigned i=0;i<n*3u;++i)assert(U16(p.ib->buf.data()+2*i)<v);
  auto& w=p.matrix[D3DTS_WORLD];worlds.push_back(w);
  const float x=eye?.032f:-.032f;
  assert(p.matrix[D3DTS_VIEW].m[3][0]==x&&p.pc[4]==-x&&p.pc[5]==0.f&&p.pc[6]==0.f);
  assert(!std::memcmp(p.vc.data(),&w.m[0][0],sizeof(D3DMATRIX)));
  assert(p.vc[16+12]==x&&p.vc[32+11]==-1.f);
  const bool blend=p.raster[D3DRS_ALPHABLENDENABLE]==TRUE;
  // RH projection, reflected X in the right eye fixture: reject the opposite
  // winding in that eye, prove the actual physical state before the DIP.
  const bool glyph=digital&&!blend&&p.tex[0]->format==D3DFMT_A8R8G8B8&&
     U32(p.tex[0]->levels.at(0).data())==0xffff8018u&&p.pc[0]==1.f&&p.pc[1]==0.f;
  assert(p.raster[D3DRS_CULLMODE]==(glyph?D3DCULL_NONE:(eye?D3DCULL_CCW:D3DCULL_CW)));
  assert(p.raster[D3DRS_ZWRITEENABLE]==(blend?FALSE:TRUE));
  assert(p.raster[D3DRS_SRCBLEND]==D3DBLEND_SRCALPHA&&p.raster[D3DRS_DESTBLEND]==D3DBLEND_INVSRCALPHA);
  assert(p.pc[19]==(blend?1.f:0.f)&&p.pc[23]==0.f);
  for(unsigned slot=0;slot<4;++slot){
   assert(p.sample[slot][D3DSAMP_MINFILTER]==D3DTEXF_LINEAR);
   assert(p.sample[slot][D3DSAMP_ADDRESSU]==D3DTADDRESS_WRAP);
   assert(p.sample[slot][D3DSAMP_SRGBTEXTURE]==FALSE);
  }
  const auto& t=*p.tex[0];const auto& bytes=t.levels.at(0);
  if(t.format==D3DFMT_DXT1){
   assert(v==3&&n==1&&bytes.at(0)==(skin?0xdd:0x55)&&bytes.at(8)==0xdd);
   if(p.pc[2]==.75f){
    assert(!blend&&p.pc[7]==-1.f);
    for(unsigned i=1;i<=3;++i){
     assert(p.tex[i]&&p.pc[11+i]==1.f);
     if(skin&&digital&&i==3){maskedUpload(*p.tex[i],false);continue;}
     if(skin&&!digital&&i==3){
      const auto& t=*p.tex[i];
      assert(t.format==D3DFMT_A8R8G8B8&&t.levels.size()==1&&t.pitch[0]==16);
      const auto* q=t.levels[0].data();
      assert(U32(q)==0xffff0000u&&U32(q+4)==0xff00ff00u);
      assert(U32(q+16)==0xffaa5500u&&U32(q+20)==0xff55aa00u);
      continue;
     }
     assert(p.tex[i]->format==D3DFMT_DXT1);
     assert(p.tex[i]->levels.at(0).at(0)==0x11u*(i+1u));
    }
    assert(p.pc[15]==7.f&&p.pc[20]==.4f&&p.pc[21]==.5f&&p.pc[22]==.6f);
    ++paint;if(w.m[0][1]!=0.f)++animated;
   }else{
    assert(p.pc[2]==.125f&&p.pc[7]==.5f);
    if(blend)++decal;else ++cutout;
   }
  }else{
   assert(t.format==D3DFMT_A8R8G8B8);
   if(blend){
    assert(p.pc[7]==.25f&&v==3&&n==1);
    // Test the actual four luminance/alpha texels with staging row padding.
    const std::uint32_t expected[]={0x06121212u,0xffa5a5a5u,0x34484848u,0x56efefefu};
    if(skin&&digital)maskedUpload(t,true);
    else for(unsigned i=0;i<4;++i)
     assert(U32(bytes.data()+t.pitch.at(0)*(i/2)+4*(i%2))==expected[i]);
    ++pane;
   }else{
    assert(digital&&U32(bytes.data())==0xffff8018u&&p.pc[0]==1.f&&p.pc[1]==0.f);
    unsigned dots=0;for(auto row:Kn5GearDetail::Pixels[gear])for(int i=0;i<3;++i)dots+=(row>>i)&1;
    assert(n==2*dots);++ink;
   }
  }
  if(t.format!=D3DFMT_DXT1||p.pc[2]!=.75f){
   for(int i=1;i<=3;++i)assert(!p.tex[i]&&p.pc[11+i]==0.f);
  }
  ++verified;return S_OK;
 }
 IsolatedEyeRaster raster(){return {this,[](void* p) noexcept{return static_cast<MaterialEye*>(p)->live();},
  [](void* p) noexcept{return static_cast<MaterialEye*>(p)->live();},
  [](void* p,UINT v,UINT n,void* m,IsolatedEyeRaster::MaterialCheck check) noexcept {
   return static_cast<MaterialEye*>(p)->inspect(v,n,m,check);
  }};}
};
void managedSmoke(){
 const auto dir=game/"ExternalCars"/"AssettoCorsa"/"Cars"/"MyCar";
 fs::create_directories(dir/"data");fs::create_directories(dir/"skins"/"Red");
 auto save=[](const fs::path& path,const Bytes& b){
  std::ofstream(path,std::ios::binary).write(reinterpret_cast<const char*>(b.data()),b.size());
 };
 Fixture base;Bytes overlay(base.b.begin()+base.dds,base.b.begin()+base.dds+136);
 overlay[128]=0xdd;save(dir/"skins"/"Red"/"Car.dds",overlay);
 selectedSlot=L"2";selectedCar=L"MyCar";mode=L"1";
 unsigned pairs=0,vetoes=0,retries=0,meshes=0;
 for(unsigned version:{5u,6u})for(bool digital:{false,true})for(bool skin:{false,true}){
  const VisualFixture car(version);
  const auto red=dir/"skins"/"Red";
  if(skin&&digital){
   save(red/"Fine.dds",masked32(true,false));
   save(red/"Inside.dds",masked32(true,true));
  }else{
   fs::remove(red/"Fine.dds");fs::remove(red/"Inside.dds");
  }
  if(skin&&!digital){
   auto tiny=overlay;
   set(tiny,12,2);set(tiny,16,2);
   tiny[128]=0; tiny[129]=0xf8; tiny[130]=0xe0;tiny[131]=7;
   tiny[132]=4;tiny[133]=14;
   save(red/"Fine.dds",tiny);
  }
  std::ofstream(dir/"data"/"analog_instruments.ini")<<car.analog;
  std::ofstream(dir/"data"/"digital_instruments.ini")<<(digital?car.digital:"");
  save(dir/"MyCar.kn5",car.b);selectedSkin=skin?L"Red":nullptr;
  {
   // Exercise actual cold manager admission; SelectSidecar alone has NOT
   // resolved the model source. Looking at UsesKn5Cockpit first deadlocks.
   IDirect3DDevice9 cold;GpuOwner body;float lift=0;fixedProbe=false;reads=0;
   assert(body.SelectSidecar(FerrariModelSlot::GenericId,17));
   assert(!body.UsesKn5Cockpit());
   auto ready=[&](){return body.PrepareManagedMono(&cold,17,lift);};
   assert(!ready()&&body.UsesKn5Cockpit());
   for(int i=0;i<5000&&!ready();++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
   assert(ready()&&reads==1&&lift==.035f&&body.HasGlassMeshes());
   assert(!body.PrepareManagedMono(&cold,7,lift));
   // Fail each distinct creation stage. The owner must retain the CPU
   // model across Reset, never publish an incomplete draw or leak COM refs.
   for(unsigned failure=0;failure<5;++failure){
    body.OnDeviceReset();
    cold.failAt=cold.allocations+(failure<2?failure+1:failure==2?0:(digital?12u:10u)+failure-2);
    cold.allocationFailure=failure==0?E_OUTOFMEMORY:D3DERR_OUTOFVIDEOMEMORY;
    cold.updateFailure=failure==2?D3DERR_OUTOFVIDEOMEMORY:S_OK;
    for(int i=0;i<64;++i)assert(!ready());
    using namespace OutRunVR::AcDebug;
    assert(allocation==(failure==0?"KN5_D3D9_OUT_OF_MEMORY":"KN5_D3D9_OUT_OF_VIDEO_MEMORY"));
    const char* expected[]{"DDS_STAGING","DDS_DEFAULT","DDS_UPDATE","MESH_VERTEX","MESH_INDEX"};
    assert(when==expected[failure]&&OutRunVR::AcDebug::car==2&&allocation==body.LastLoadFailureName());
    assert(reads==1&&std::string(body.PreparationName())=="FAILED");
    for(const auto& r:cold.staged)assert(!r.refs&&!r.locked);
   }
   cold.failAt=0;cold.updateFailure=S_OK;
   body.OnDeviceReset();
   for(int i=0;i<64&&!ready();++i){}
   assert(ready()&&reads==1);
  }
  for(unsigned fault=0;fault<=5;++fault){
   IDirect3DDevice9 d;Resource stock{0,200};d.p.vb=d.p.ib=d.p.vs=d.p.ps=d.p.decl=&stock;
   d.p.tex.fill(&stock);d.p.freq={3,4};d.p.sample[3].fill(0x1234);d.p.vc.fill(42.f);d.p.pc.fill(-111.f);
   const Physical before=d.p;const auto slot=FerrariModelSlot::GenericId;
   {
    GpuOwner body;assert(body.SelectSidecar(slot,17)&&body.SelectionMatches(slot,2));
    reads=0;float lift=0;assert(!body.SafeFloorLift(0,lift));
    for(int i=0;i<5000&&!body.SafeFloorLift(0,lift);++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    assert(body.Loaded()&&reads==1&&lift==.035f);
    auto upload=[&](){
     for(int i=0;i<64;++i){const bool ok=body.EnsureResources(&d);
      assert(body.ReadyForCandidateSeed(&d,slot,17)==ok);if(ok)return true;
     }return false;
    };
    // A held fixed-function flag or failed SM3 preparation must not silently
    // draw only the original base colour. On reset the same CPU model recovers.
    fixedProbe=true;assert(!upload()&&std::string(body.LastLoadFailureName())=="KN5_VISUAL_REQUIRES_SHADER_ROUTE");
    assert(OutRunVR::AcDebug::stage=="GPU_FAILED"&&OutRunVR::AcDebug::detail==body.LastLoadFailureName());
    assert(!d.shaderAttempts&&!d.allocations);
    body.OnDeviceReset();fixedProbe=false;d.shaderFail=true;
    assert(!upload()&&std::string(body.LastLoadFailureName())=="KN5_AC_SHADER_UNAVAILABLE"&&d.shaderAttempts==1);
    for(auto& r:d.staged)assert(!r.refs&&!r.locked);
    body.OnDeviceReset();d.shaderFail=false;
    assert(upload()&&d.shaderAttempts==2);
    assert(OutRunVR::AcDebug::stage=="GPU_READY"&&OutRunVR::AcDebug::detail=="KN5_AC_MATERIAL_SHADER");
    assert(std::string(body.MaterialModeName())=="KN5_AC_MATERIAL_SHADER"&&body.HasGlassMeshes());
    assert(body.NormalMapsInAsset()==1u&&body.NormalMapsOnGpu()==1u);
    assert(body.AcReflectionMasksOnGpu()==1u&&body.AcDetailMapsOnGpu()==1u);
    assert(body.OrmMapsInAsset()==0u&&body.OrmMapsOnGpu()==0u);
    auto gen=body.CandidateResourceGeneration(&d,slot,17);assert(gen);
    if(!fault){
      // One clean preview failure before any submission must not turn the
      // next 120 race frames into stock. Reuse the very same KN5 upload.
      assert(body.AllowIsolatedCandidateSeed(9,true));
      assert(!body.CandidateResourceCurrent(&d,slot,2,gen,9));
      MaterialEye mono{d,body,0,0,skin,digital,gen};mono.preview=true;
      auto raster=mono.raster();
      D3DMATRIX w{},v{},p{};for(int i=0;i<4;++i)w.m[i][i]=v.m[i][i]=p.m[i][i]=1;
      w.m[3][1]=lift;p.m[2][3]=-1.f;v.m[3][0]=-.032f;p.m[2][0]=-.13f;
      auto sample=SanitizeDashboardTelemetry(112.5f,3100,0);
      auto draw=[&](unsigned pose){return body.DrawNativeScene(&d,w,v,p,sample,0,12,pose,0,&raster);};
      assert(!draw(0).isolatedEyeComplete&&!mono.verified);
      raster.desktop=true;
      assert(!draw(7).isolatedEyeComplete&&!mono.verified);
      const auto allocations=d.allocations;
      d.failCreate=true;const auto blocked=draw(0);d.failCreate=false;
      assert(!blocked.isolatedEyeComplete&&!blocked.receipt.possiblySubmitted&&
             blocked.receipt.stateRestored&&!blocked.receipt.stateMayBeDirty&&before.Same(d.p));
      assert(!body.AllowIsolatedCandidateSeed(10,true));
      mono.preview=false;
      assert(body.AllowIsolatedCandidateSeed(9)&&!body.IsolatedCandidateSeedAdmitted(9,true));
      const auto result=draw(0);
      assert(d.allocations==allocations&&reads==1);
      assert(result.isolatedEyeComplete&&result.receipt.stateRestored&&before.Same(d.p));
      assert(mono.paint==3&&mono.animated==2&&mono.pane==1&&mono.decal==1);
    }
    assert(body.AllowIsolatedCandidateSeed(9));
    const unsigned count=fault?1u:8u;
    for(unsigned gear=0;gear<count;++gear){
     const auto sample=SanitizeDashboardTelemetry(112.5f,3100,gear);
     assert(body.Kn5DashboardReady(sample));
     MaterialEye left{d,body,0,gear,skin,digital,gen};
     MaterialEye right{d,body,1,gear,skin,digital,gen};
     D3DMATRIX world{},view{},proj{};for(int i=0;i<4;++i)world.m[i][i]=view.m[i][i]=proj.m[i][i]=1.f;
     world.m[3][1]=lift;proj.m[2][3]=-1.f;
     for(auto pass:{IsolatedMeshPass::OpaqueOnly,IsolatedMeshPass::GlassOnly}){
      for(auto* eye:{&left,&right}){
       const bool fail=eye==&right&&fault&&pass==IsolatedMeshPass::GlassOnly;
       eye->fault=fail?fault:0;view.m[3][0]=eye->eye?.032f:-.032f;
       proj.m[0][0]=eye->eye?-1.f:1.f;proj.m[2][0]=eye->eye?.17f:-.13f;
       auto raster=eye->raster();const unsigned old=eye->verified;
       const auto result=body.DrawNativeScene(&d,world,view,proj,sample,0,12,7,0,&raster,pass);
       assert(result.isolatedEyeComplete==!fail&&result.receipt.stateRestored&&!result.receipt.stateMayBeDirty);
       assert(result.receipt.submittedMeshes==eye->verified-old&&before.Same(d.p));
       assert(!stock.refs&&!d.fvfDecl.refs);
      }
     }
     for(auto* eye:{&left,&right}){
      assert(eye->paint==3&&eye->animated==2&&eye->cutout==1&&eye->ink==digital);
      assert(eye->pane==(eye==&right&&fault?0u:1u)&&eye->decal==eye->pane);
      meshes+=eye->verified;
     }
     if(!fault){
      assert(left.worlds.size()==right.worlds.size()&&!memcmp(left.worlds.data(),right.worlds.data(),left.worlds.size()*sizeof(D3DMATRIX)));
      ++pairs;
     }else ++vetoes;
    }
    // No D3D reset occurred at the finish line. A previous admission must
    // expire, but known-good managed bytes must be ready for a fresh scene.
    activeBody=&body;Game::device=&d;Settings::VREnabled=version==6;
    requested=Settings::VREnabled?AcMode::Stereo:AcMode::Desktop;
    const auto resets=GlobalF50PoseFilter().resets;
    Frame::Enter(STATE_GAME);
    const auto alloc=d.allocations,updates=d.blocksUpdated;
    const auto saved=d.staged;
    Frame::Enter(STATE_GOAL);
    assert(!body.CandidateResourceCurrent(&d,slot,17,gen,9)&&!body.IsolatedCandidateSeedAdmitted(9));
    assert(GlobalF50PoseFilter().resets==resets+1);
    if(!fault){
     const auto next=body.CandidateResourceGeneration(&d,slot,17);
     assert(next&&next!=gen);
     Frame::Enter(STATE_GOAL);
     assert(body.CandidateResourceGeneration(&d,slot,17)==next);
     assert(Settings::VREnabled?body.EnsureResources(&d):body.PrepareManagedMono(&d,17,lift));
     assert(body.AllowIsolatedCandidateSeed(10)&&body.CandidateResourceCurrent(&d,slot,17,next,10));
     assert(d.allocations==alloc&&d.blocksUpdated==updates&&reads==1);
     for(unsigned i=0;i<saved.size();++i){
      const auto& a=saved[i];const auto& b=d.staged[i];
      assert(a.refs==b.refs&&a.buf==b.buf&&a.levels==b.levels&&!b.locked);
     }
     if(!skin){
      Frame::Enter(STATE_MENU);
      assert(!body.ReadyForCandidateSeed(&d,slot,17));
     }else{
      Frame::Enter(STATE_GAME);
      const auto returned=body.CandidateResourceGeneration(&d,slot,17);
      assert(returned&&returned!=next&&!body.IsolatedCandidateSeedAdmitted(10));
      assert(d.allocations==alloc&&d.blocksUpdated==updates);
     }
    }else assert(!body.ReadyForCandidateSeed(&d,slot,17));
    Frame::ReleaseExternalBeforeDeviceReset();
    assert(!body.CandidateResourceCurrent(&d,slot,17,gen,9));
    assert(!d.shaderVS.refs&&!d.shaderPS.refs);
    for(auto& r:d.staged)assert(!r.refs&&!r.locked);
    assert(upload()&&reads==1&&body.AllowIsolatedCandidateSeed(10)&&body.CandidateResourceGeneration(&d,slot,17)!=gen);
    // Replacing the device, route, manager selection or owner must not
    // keep buffers alive simply because the previous draw was healthy.
    IDirect3DDevice9 other;
    Frame::Enter(STATE_GAME);
    switch(fault){
     case 0:Game::device=&other;break;
     case 1:Settings::VREnabled=!Settings::VREnabled;break;
     case 2:Settings::VRExternalFerrariTestCarId.id=7;break;
     case 3:Settings::VRF50ExternalModel=true;break;
     case 4:requested=AcMode::Off;break;
     case 5:Frame::ReleaseExternalBeforeDeviceReset();break;
    }
    Frame::Enter(STATE_GOAL);
    assert(!body.ReadyForCandidateSeed(&d,slot,17));
    Settings::VRExternalFerrariTestCarId.id=2;Settings::VRF50ExternalModel=false;
    if(!fault){
     // Merely entering GAME without a race seed cannot lend a valid menu
     // receipt to GOAL, even if the same car and native device are ready.
     Game::device=&d;Frame::Enter(STATE_SELECTOR);
     assert(upload()&&reads==1&&body.AllowIsolatedCandidateSeed(11,true));
     Frame::Enter(STATE_GAME);Frame::Enter(STATE_GOAL);
     assert(!Frame::AcGoalGpuGeneration&&!body.ReadyForCandidateSeed(&d,slot,2));
    }
    activeBody=nullptr;Game::device=nullptr;
    ++retries;
   }
   assert(!d.shaderVS.refs&&!d.shaderPS.refs);
   for(auto& r:d.staged)assert(!r.refs&&!r.locked);
  }
 }
 std::cout<<"AC_GOAL_GPU_PASS 8 managed transitions, 40 clean-failure releases, 48 invalidations; reset/reupload verified\n";
 std::cout<<"KN5_MANAGED_MATERIAL_UPLOAD_DRAW_PASS "<<pairs<<" mock stereo pairs, "<<meshes
   <<" verified mesh calls, "<<vetoes<<" vetoed right-eye passes, "<<retries<<" reset/reuploads\n";
}
"""

src+=(tests/'kn5_wholecar_fixture.inc').read_text()
dxt='void useDxt3(' in fixture
src=src.replace('false,DXT3_PRESENT','false,true' if dxt else 'false').replace('DXT3_REWRITE','if(dxt3)useDxt3(g);' if dxt else '')
with tempfile.TemporaryDirectory() as tmp:
    cpp=Path(tmp)/'kn5stereo.cpp';exe=cpp.with_suffix('')
    cpp.write_text(src)
    mini=Path(tmp)/'miniz.o'
    subprocess.run(['gcc','-O2','-c',str(game.parents[2]/'external/miniz/miniz.c'),'-o',str(mini)],check=True)
    subprocess.run(['g++','-std=c++17','-O1','-Wall','-Wextra','-Werror','-pedantic','-pthread','-I',str(game),str(cpp),str(mini),'-o',str(exe)],check=True)
    subprocess.run([str(exe),tmp],check=True)
