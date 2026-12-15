// Included by tests/kn5_stereo_upload_smoke.py after the existing device mock.
// Entirely original analytical fixture. No AC, Ferrari or game data. UV carries
// a component ID so the raster witness can follow merged & uploaded meshes.
// This is a submission proof, not a camera-hook, image or runtime test.
#include "ac_vehicle_identity.hpp"
namespace TestCar {
using Pos = std::array<float,3>;
using IX = std::vector<unsigned>;
Mat place(float x,float y,float z,bool reflect=false) {
    auto m=Identity; if(reflect)m[0]=-1; m[12]=x;m[13]=y;m[14]=z;return m;
}
void solid(Bytes& b,const std::string& id,unsigned tag,const std::vector<Pos>& verts,
           const IX& indices,unsigned mat=0,bool visible=true,float lodin=0,bool renderable=true) {
    put(b,2);name(b,id);put(b,0);b.insert(b.end(),{1,1,std::uint8_t(visible),0});
    put(b,verts.size());
    for(const auto& p:verts) {
        for(float x:p)real(b,x);
        for(float x:{0.f,1.f,0.f,tag/64.f,.4375f,1.f,0.f,0.f})real(b,x);
    }
    put(b,indices.size()); for(auto i:indices){assert(i<verts.size());b.push_back(i&255);b.push_back(i>>8);}
    put(b,mat);put(b,0);real(b,lodin);real(b,75);real(b,0);real(b,0);real(b,0);real(b,3);b.push_back(renderable);
}
void box(Bytes& b,const std::string& id,unsigned tag,const Pos& c,const Pos& d,
         unsigned mat=0,bool visible=true,float lodin=0,bool renderable=true) {
    std::vector<Pos> p(8);
    for(int i=0;i<8;++i)for(int j=0;j<3;++j)p[i][j]=c[j]+((i>>j)&1?d[j]:-d[j])*.5f;
    solid(b,id,tag,p,{0,2,3,0,3,1,4,5,7,4,7,6,0,1,5,0,5,4,2,6,7,2,7,3,0,4,6,0,6,2,1,3,7,1,7,5},mat,visible,lodin,renderable);
}
void tyre(Bytes& b,const std::string& id,unsigned tag) {
    std::vector<Pos> p;IX ix;
    for(unsigned i=0;i<16;++i) {
        const auto t=float(i)*.39269908f;
        for(float x:{-.11f,.11f})p.push_back({x,.32f*std::sin(t),.32f*std::cos(t)});
        const unsigned a=i*2,b=((i+1)%16)*2;
        ix.insert(ix.end(),{a,a+1,b+1,a,b+1,b});
    }
    solid(b,id,tag,p,ix);
}
struct Shape : VisualFixture {
    Shape(unsigned version,bool outside=true,bool duplicate=false):VisualFixture(version){
        b.resize(root);
        transform(b,"ROOT",2u+unsigned(outside)+5u);
        transform(b,"COCKPIT_HR",5u);
        box(b,"DASH",1,{0,.40,.34},{1.43,.64,.21});
        transform(b,"STEER_HR",1,place(.38,.75,.145));
        box(b,"STEERING",2,{0,0,0},{.28,.28,.035});
        transform(b,"ARROW_SPEED",1,place(.41,.752,.21));
        box(b,"SPEED",3,{0,.025,0},{.004,.052,.003});
        transform(b,"ARROW_RPM",1,place(.33,.752,.21));
        box(b,"RPM",4,{0,.025,0},{.004,.052,.003});
        transform(b,"DISPLAY_DATA",0,place(.25,.73,.21));
        solid(b,"WINDSCREEN",5,{{-.84f,.68f,.80f},{.84f,.68f,.80f},{.72f,1.14f,.21f},{-.72f,1.14f,.21f}},
              {0,1,2,0,2,3},1);
        if (outside) {
            transform(b,"EXTERIOR",8);
            box(b,"CHASSIS",6,{0,.30,0},{1.91,.42,4.44});
            box(b,"NOSE",7,{0,.515,1.63},{1.83,.09,1.14});
            box(b,"TAIL",8,{0,.66,-1.9},{1.80,.14,.25});
            box(b,"ROOF",9,{0,1.14,-.39},{1.45,.12,1.3});
            const char* labels[]={"LF","RF","LR","RR"};
            for(unsigned j=0;j<4;++j) {
                const float x=(j%2?-.81f:.81f),z=j<2?1.32f:-1.32f;
                transform(b,std::string("WHEEL_")+labels[j],3,place(x,.32,z,(j%2)==1));
                tyre(b,std::string("TYRE_")+labels[j],10+j);
                box(b,std::string("RIM_")+labels[j],14+j,{.11f,0,0},{.035,.31,.31});
                box(b,std::string("RIM_BLUR_")+labels[j],20+j,{.11f,0,0},{.035,.33,.33});
            }
        }
        transform(b,"COCKPIT_LR",1,Identity,duplicate);
        box(b,"LOW_CABIN",24,{0,.7,0},{1.4,.1,.1});
        box(b,"OPTIONAL_INVISIBLE",25,{0,-.6,0},{1,1,1},0,false);
        box(b,"OPTIONAL_UNRENDERABLE",26,{0,-.6,0},{1,1,1},0,true,0,false);
        box(b,"LOD_FAR",27,{0,-.6,0},{1,1,1},0,true,50);
        box(b,"DAMAGE_GLASS_FRONT",28,{0,-.6,0},{1,1,1},1);
    }
};
struct Seen {
    unsigned mask=0,tri=0,gear=0,dials=0,verts=0,calls=0;
    std::array<unsigned,18> indexed{};
    Pos low{99,99,99},high{-99,-99,-99};
    void vertex(const Vertex& v) {
        if(v.v!=.4375f)return;
        unsigned tag=unsigned(std::lround(v.u*64));assert(tag>=1&&tag<=28);mask|=1u<<tag;
        auto xyz=Pos{v.x,v.y,v.z};
        for(int n=0;n<3;++n){low[n]=std::min(low[n],xyz[n]);high[n]=std::max(high[n],xyz[n]);}
        if(tag==7)assert(v.z<-1.f);
        if(tag==8)assert(v.z>1.f);
        if(tag>=10&&tag<=17){
            const auto j=(tag-10)%4u;
            assert((j%2?1:-1)*v.x>.68f);
            assert((j<2?-1:1)*v.z>.98f);
            if(tag>=14)assert(std::abs(v.x)>.90f);
        }
        ++verts;
    }
    void full() const {
        assert(mask==0x3fffeu);
        assert(std::abs(low[0]+.955f)<1e-4f&&std::abs(high[0]-.955f)<1e-4f);
        assert(std::abs(low[1])<1e-4f&&std::abs(high[1]-1.20f)<1e-4f);
        assert(std::abs(low[2]+2.22f)<1e-4f&&std::abs(high[2]-2.22f)<1e-4f);
        assert(verts==228u); // 12 boxes, 4 tyres and one windshield
        for(unsigned i=1;i<=17;++i){
            const auto expected=i==5 ? 2u : (i>=10 && i<=13 ? 32u : 12u);
            assert(indexed[i]==expected);
        }
    }
};
struct Trace {
    GpuOwner& owner; IDirect3DDevice9& d; std::uint64_t gen; bool skin; float viewX, viewZ; Seen seen{};bool selected4K=false,embeddedPaint=false;
    float speedDegrees=0,rpmDegrees=0;
    bool active(){return owner.CandidateResourceCurrent(&d,FerrariModelSlot::GenericId,17,gen,9);}
    IsolatedEyeRaster raster(){return {this,[](void* x)noexcept{return static_cast<Trace*>(x)->active();},
        [](void* x)noexcept{return static_cast<Trace*>(x)->active();},
        [](void* x, UINT count,UINT tri,void* ctx,IsolatedEyeRaster::MaterialCheck check)noexcept -> HRESULT {
            auto& self=*static_cast<Trace*>(x);auto& d=self.d;auto& p=d.p;auto& s=self.seen;
            assert(self.active()&&check&&check(ctx));
            assert(p.vs==&d.shaderVS&&p.ps==&d.shaderPS&&p.vb&&p.ib&&p.tex[0]);
            assert(p.vb->buf.size()==count*sizeof(Vertex)&&p.ib->buf.size()==tri*3u*2u);
            const auto& world=p.matrix[D3DTS_WORLD];const auto& view=p.matrix[D3DTS_VIEW];
            assert(view.m[3][0]==self.viewX&&view.m[3][2]==self.viewZ);
            const bool blend=p.raster[D3DRS_ALPHABLENDENABLE]==TRUE;
            assert(p.raster[D3DRS_ZWRITEENABLE]==(blend?FALSE:TRUE));
            unsigned bmask=0;
            for(unsigned i=0;i<count;++i) {
                Vertex v;std::memcpy(&v,p.vb->buf.data()+i*sizeof(v),sizeof(v));
                s.vertex(v);if(v.v==.4375f)bmask|=1u<<unsigned(std::lround(v.u*64));
            }
            for(unsigned i=0;i<tri;++i) {
                unsigned tag=0;
                for(unsigned j=0;j<3;++j) {
                    const auto idx=U16(p.ib->buf.data()+(i*3u+j)*2u);
                    assert(idx<count);
                    if(!bmask)continue; // procedural gear digit
                    Vertex v;std::memcpy(&v,p.vb->buf.data()+idx*sizeof(v),sizeof(v));
                    const unsigned id=unsigned(std::lround(v.u*64));
                    assert(v.v==.4375f && id>=1 && id<=17 && (!tag||tag==id));
                    tag=id;
                }
                if(tag)++s.indexed.at(tag);
            }
            assert(p.raster[D3DRS_CULLMODE]==(bmask?D3DCULL_CW:D3DCULL_NONE));
            if(bmask) {
                assert(blend==(bmask==(1u<<5)));
                if(!blend&&self.embeddedPaint) {
                    const auto* tex=p.tex[0];
                    assert(tex->format==D3DFMT_A8R8G8B8&&tex->levels.size()==1&&tex->pitch[0]==16);
                    const auto& data=tex->levels[0];
                    for(unsigned y=0;y<2;++y) {
                        const auto* row=data.data()+y*16;
                        for(unsigned x=0;x<2;++x){
                            const auto k=y*2+x;const auto* pixel=row+4*x;
                            assert(pixel[0]==30+k&&pixel[1]==20+k&&pixel[2]==10+k&&pixel[3]==40+k);
                        }
                        for(unsigned pad=8;pad<16;++pad)assert(row[pad]==0xdd);
                    }
                }else if(!blend){assert(p.tex[0]->format==D3DFMT_DXT1);assert(p.tex[0]->levels[0][0]==(self.skin?0xdd:0x55));}
                if(!blend&&self.selected4K) {
                    for(unsigned stage:{1u,2u}){
                        const auto* map=p.tex[stage];
                        assert(map&&map->format==D3DFMT_A8R8G8B8&&map->levels.size()==1);
                        const auto pitch=4096u*4u+8u;
                        assert(map->pitch[0]==int(pitch)&&map->levels[0].size()==4096u*pitch);
                        const auto& pixels=map->levels[0];
                        for(unsigned y:{0u,1u,1023u,4095u}) {
                            const auto i=y*pitch;
                            assert(pixels[i]==stage*0x11u+(y&31u));
                            assert(pixels[i+4096u*4u-1]==stage*0x11u);
                            for(unsigned x=4096u*4u;x<pitch;++x)assert(pixels[i+x]==0xdd);
                        }
                    }
                }
                // Static needles may batch with other opaque parts, but must
                // still be drawn at rest. Live needles must rotate separately.
                if(world.m[0][1]!=0){
                    assert(bmask==8||bmask==16);
                    s.dials|=bmask==8?DashboardSpeedNeedleBit:DashboardRpmNeedleBit;
                    if(self.speedDegrees){
                        // Independent row-vector oracle: both pivots point down
                        // car -Z in this fixture. Observe the actual draw matrix.
                        const float a=(bmask==8?self.speedDegrees:self.rpmDegrees)*.01745329252f;
                        assert(std::abs(world.m[0][0]-std::cos(a))<2e-5f);
                        assert(std::abs(world.m[0][1]+std::sin(a))<2e-5f);
                    }
                }
                if(bmask&((1u<<6)|(1u<<7)|(1u<<8)|(1u<<9))) {
                    // Chassis must not inherit any moving gauge transform.
                    assert(world.m[0][1]==0&&std::abs(world.m[3][1]-.035f)<1.e-5f);
                }
                s.tri+=tri;
            }else {++s.gear;assert(!blend&&p.tex[0]->format==D3DFMT_A8R8G8B8);}
            ++s.calls;return S_OK;
        }};}
};
// Build a structurally valid large car, NOT a file with bytes appended after
// the root. 64 ordinary BC1 2048x2048 images precede all material-referenced
// images and all geometry. They are intentionally unreferenced. This proves
// file size is distinct from the selected GPU payload, not a 128 MiB VRAM test.
std::uintmax_t saveLarge(const fs::path& path,const Shape& shape) {
    const auto& b=shape.b;
    const auto count=shape.textures;
    assert(U32(b.data()+count)==5u);
    Bytes head(b.begin(),b.begin()+count);put(head,64u+5u);
    Bytes dds(b.begin()+shape.dds,b.begin()+shape.dds+128);
    constexpr unsigned bytes=2048u*2048u/2u;
    assert(U32(dds.data())==0x20534444u&&U32(dds.data()+84)==0x31545844u);
    set(dds,8,0x81007u);set(dds,12,2048u);set(dds,16,2048u);set(dds,20,bytes);
    dds.resize(128u+bytes,0u);
    std::ofstream f(path,std::ios::binary|std::ios::trunc);
    auto write=[&](const Bytes& v){
        f.write(reinterpret_cast<const char*>(v.data()),static_cast<std::streamsize>(v.size()));
        assert(f.good());
    };
    write(head);
    for(unsigned i=0;i<64u;++i) {
        Bytes record;put(record,1);name(record,"Optional_"+std::to_string(i)+".dds");
        put(record,static_cast<unsigned>(dds.size()));dds[128]=std::uint8_t(i);
        write(record);write(dds);
    }
    assert(static_cast<std::streamoff>(f.tellp())>134217728);
    write(Bytes(b.begin()+count+4,b.end()));
    f.close();assert(f.good());return fs::file_size(path);
}
// An independent case where *selected* uncompressed GPU textures alone
// exceed 112 MiB. Preserve explicit row markers to catch mip/stride errors.
std::uintmax_t saveSelected4K(const fs::path& path,const Shape& shape) {
    const auto& b=shape.b;
    std::ofstream f(path,std::ios::binary|std::ios::trunc);
    auto write=[&](const std::uint8_t* first,std::size_t n){
        f.write(reinterpret_cast<const char*>(first),static_cast<std::streamsize>(n));
        assert(f.good());
    };
    auto pos=shape.textures+4u;
    write(b.data(),pos);
    for(unsigned i=0;i<5u;++i){
        const auto start=pos;
        pos+=8u+U32(b.data()+pos+4u);
        const auto size=U32(b.data()+pos);pos+=4u;
        assert(size==136u&&pos+size<=b.size());
        if(i==1||i==2){
            write(b.data()+start,pos-start-4u);
            Bytes h;put(h,128u+4096u*4096u*4u);
            h.insert(h.end(),b.begin()+pos,b.begin()+pos+128u);
            set(h,4+8,0x100fu);set(h,4+12,4096);set(h,4+16,4096);set(h,4+20,4096u*4u);
            set(h,4+80,0x41);set(h,4+84,0);set(h,4+88,32);
            set(h,4+92,0xff0000);set(h,4+96,0xff00);set(h,4+100,0xff);set(h,4+104,0xff000000);
            write(h.data(),h.size());
            Bytes row(4096u*4u,std::uint8_t(i*0x11u));
            for(unsigned y=0;y<4096;++y){
                row[0]=std::uint8_t(i*0x11u+(y&31u));write(row.data(),row.size());
            }
        }else write(b.data()+start,pos-start+size);
        pos+=size;
    }
    write(b.data()+pos,b.size()-pos);
    f.close();assert(f.good());return fs::file_size(path);
}
void run() {
    auto dir=game/"ExternalCars"/"AssettoCorsa"/"Cars"/"qa_wholecar";
    fs::create_directories(dir/"data");fs::create_directories(dir/"skins"/"Test Red");
    auto save=[](const fs::path& path,const Bytes& b){
        std::ofstream out(path,std::ios::binary);out.write(reinterpret_cast<const char*>(b.data()),b.size());assert(out.good());
    };
    mode=L"1";selectedSlot=L"2";selectedCar=L"qa_wholecar";selectedSkin=nullptr;
    fixedProbe=false; unsigned passes=0,calls=0;
    const auto panel=dir/"display.kn5";
    const auto slot=FerrariModelSlot::GenericId;
    Fixture base;Bytes red(base.b.begin()+base.dds,base.b.begin()+base.dds+136);
    red[128]=0xdd;save(dir/"skins"/"Test Red"/"Car.dds",red);
    // Invalid binary stand-in, not encrypted content. Never retry another
    // LOD, collider or folder-name model if the selected file cannot load.
    const auto bad=Bytes(128,0xa5);
    save(dir/"qa_wholecar.kn5",bad);save(dir/"collider.kn5",bad);save(dir/"far.kn5",bad);
    Shape sample(6);std::ofstream(dir/"data"/"analog_instruments.ini")<<sample.analog;
    std::ofstream(dir/"data"/"lods.ini")<<"[LOD_0]\nFILE=display.kn5\n[LOD_1]\nFILE=far.kn5\n";
    int native=0;
    auto wait=[&](GpuOwner& owner,float& lift){
        reads=configs=0;pathRead.clear();
        assert(AcNativeSelected(native,native,2));
        assert(owner.SelectSidecar(slot,AcMenuVariant(native))&&owner.SelectionMatches(slot,2));
        assert(!owner.SelectionMatches(slot,AcMenuVariant(1))&&!owner.SelectionMatches(slot,AcMenuVariant(2)));
        for(int n=0;n<5000;++n){
            if(owner.SafeFloorLift(0,lift))return true;
            if(std::string(owner.PreparationName())=="FAILED")return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }assert(false);return false;
    };
    auto refuse=[&](const std::string& reason){
        GpuOwner owner;float lift=0;assert(!wait(owner,lift)&&!owner.Loaded()&&!owner.HasGlassMeshes());
        assert(owner.UsesKn5Cockpit()&&std::string(owner.PreparationName())=="FAILED");
        assert(std::string(owner.LastLoadFailureName())==reason);
        assert(reads<=1&&(!reads||pathRead==panel));
        std::cout<<"REFUSED "<<reason<<" bodyReads="<<reads<<"\n";
    };
    refuse("KN5_MAIN_FILE_MISSING");save(panel,bad);refuse("KN5_SIGNATURE");
    auto altered=sample.b;set(altered,6,73);save(panel,altered);refuse("KN5_VERSION");
    save(panel,sample.b);selectedSkin=L"Missing";refuse("KN5_SKIN_MISSING_OR_UNSAFE");selectedSkin=nullptr;
    std::ofstream(dir/"data"/"analog_instruments.ini")<<"[RPM_INDICATOR]\nSTEP=0.03\n";
    refuse("KN5_GAUGE_SPEED_SECTION");std::ofstream(dir/"data"/"analog_instruments.ini")<<sample.analog;
    // Visible windows and a dashboard must not authorize hiding the stock
    // body. A sibling LR cabin must not be drawn over an active HR cabin.
    for(int n=0;n<2;++n) {
        Shape f(6,n,n);Model m;std::string error;Kn5DataFiles data{{"analog_instruments.ini",f.analog}};
        bool accepted=ParseExternalKn5Visual(f.b.data(),f.b.size(),m,error,data);
        Seen s;
        if(accepted)for(auto&& mesh:m.meshes)for(auto&& v:mesh.vertices)s.vertex(v);
        std::cout<<"KN5_COVERAGE_OBSERVATION "<<(n?"DUAL_CABIN":"CABIN_ONLY")
                 <<" accepted="<<accepted<<" meshes="<<m.meshes.size()
                 <<" chassis="<<bool(s.mask&(1u<<6))<<" hr="<<bool(s.mask&(1u<<1))
                 <<" lr="<<bool(s.mask&(1u<<24))<<" reason="<<(error.empty()?"-":error)<<"\n";
        if(n)assert(accepted&&s.mask==0x3fffeu&&s.verts==228u&&m.triangles==274u);
        else assert(!accepted&&error=="KN5_NO_EXTERIOR_BODY");
    }
    // A live LR-only cabin must not be discarded because another parent
    // has an HR, or because of an empty HR sibling under the same parent.
    {
        Shape lowOnly(6,true,false);
        const std::string marker="COCKPIT_HR";
        auto at=std::search(lowOnly.b.begin(),lowOnly.b.end(),marker.begin(),marker.end());
        assert(at!=lowOnly.b.end());at[8]='L';
        set(lowOnly.b,lowOnly.root+12,10u);
        transform(lowOnly.b,"COCKPIT_HR",0);
        transform(lowOnly.b,"OTHER_PARENT",1);
        transform(lowOnly.b,"COCKPIT_HR",1);
        box(lowOnly.b,"OTHER_DASH",24,{0,.7,0},{1.4,.1,.1});
        Model m;std::string error;
        assert(ParseExternalKn5Visual(lowOnly.b.data(),lowOnly.b.size(),m,error,
            {{"analog_instruments.ini",lowOnly.analog}}));
        assert(m.meshes.size()==18u&&m.dashboardBindings.size()==2u);
    }
    auto submit=[&](bool skin,bool gear,const Shape& body,bool selected4K=false,bool embeddedPaint=false,
                    unsigned live=DashboardBothNeedles,bool repaired=false,bool omitted=false){
        native=skin?15:0;
        const auto beforeBytes=fs::file_size(panel);
        selectedSkin=skin?L"Test Red":nullptr;
        std::ofstream(dir/"data"/"digital_instruments.ini")<<((gear||omitted)?body.digital:"");
        IDirect3DDevice9 d;Resource stock{0,200};
        GpuOwner owner;float lift=0;
        if(!wait(owner,lift)){
            std::cerr<<"worker rejected "<<beforeBytes<<" byte KN5: "<<owner.LastLoadFailureName()<<"\n";
            assert(false);
        }
        assert(owner.Loaded()&&reads==1&&pathRead==panel&&owner.UsesKn5Cockpit());
        assert(std::abs(lift-.035f)<1e-5f);
        d.p.vb=d.p.ib=d.p.vs=d.p.ps=d.p.decl=&stock;
        d.p.tex.fill(&stock);d.p.freq={3,4};auto before=d.p;
        bool ready=false;for(int n=0;n<128&&!ready;++n)ready=owner.EnsureResources(&d);
        assert(ready&&owner.HasGlassMeshes()&&owner.AllowIsolatedCandidateSeed(9));
        assert(owner.AcReflectionMasksOnGpu()==1&&owner.AcDetailMapsOnGpu()==1&&owner.NormalMapsOnGpu()==1);
        assert(d.blocksUpdated==(gear?6u:5u)); // no optional texture upload
        auto gen=owner.CandidateResourceGeneration(&d,slot,AcMenuVariant(native));assert(gen);
        assert(!owner.CandidateResourceGeneration(&d,slot,AcMenuVariant(2)));
        assert(!owner.CandidateResourceGeneration(&d,slot,AcMenuVariant(1)));
        const auto telemetry=SanitizeDashboardTelemetry(120.f,3750.f,4);assert(owner.Kn5DashboardReady(telemetry));
        assert(owner.DashboardNeedleCoverage()==live&&!owner.Kn5DashboardReady({}));
        const char* event=live==DashboardBothNeedles?"":live==DashboardRpmNeedleBit?"GAUGE_STATIC_SPEED":
            live==DashboardSpeedNeedleBit?"GAUGE_STATIC_RPM":"GAUGE_STATIC_BOTH";
        assert(OutRunVR::AcDebug::staticGauges==event);
        for(float eye:{0.f,-.032f,.032f}) for(float depth:{-5.f,0.f}) {
            Trace t{owner,d,gen,skin,eye,depth};t.selected4K=selected4K;t.embeddedPaint=embeddedPaint;auto raster=t.raster();
            D3DMATRIX world{},view{},proj{};for(int i=0;i<4;++i)world.m[i][i]=view.m[i][i]=proj.m[i][i]=1.f;
            world.m[3][1]=lift;view.m[3][0]=eye;view.m[3][2]=depth;proj.m[2][3]=-1;
            for(auto phase:{IsolatedMeshPass::OpaqueOnly,IsolatedMeshPass::GlassOnly}) {
                auto res=owner.DrawNativeScene(&d,world,view,proj,telemetry,0,12,7,0,&raster,phase);
                assert(res.isolatedEyeComplete&&res.receipt.stateRestored&&!res.receipt.stateMayBeDirty&&before.Same(d.p));
            }
            t.seen.full();assert(t.seen.tri==274&&t.seen.dials==live&&t.seen.gear==unsigned(gear));
            ++passes;calls+=t.seen.calls;
        }
        if(repaired){
            struct Sample {float speed;unsigned rpm;float speedDeg,rpmDeg;};
            const Sample points[]={{0,0,10,20},{50,1500,25,35},{100,3000,40,50},
                                   {150,5250,70,95},{200,7500,100,140},{500,15000,100,140}};
            unsigned frames=0;
            for(auto v:points){
                auto sample=SanitizeDashboardTelemetry(v.speed,v.rpm,4);
                assert(owner.Kn5DashboardReady(sample));
                for(float eye:{0.f,-.032f,.032f}){
                    Trace t{owner,d,gen,skin,eye,0};t.speedDegrees=v.speedDeg;t.rpmDegrees=v.rpmDeg;
                    auto raster=t.raster();raster.desktop=eye==0.f;
                    D3DMATRIX w{},view{},proj{};for(int i=0;i<4;++i)w.m[i][i]=view.m[i][i]=proj.m[i][i]=1.f;
                    w.m[3][1]=lift;view.m[3][0]=eye;proj.m[2][3]=-1;
                    auto submitPass=[&](IsolatedMeshPass phase){
                        auto draw=owner.DrawNativeScene(&d,w,view,proj,sample,0,30+frames,raster.desktop?0:70+frames,0,&raster,phase);
                        assert(draw.isolatedEyeComplete&&draw.receipt.stateRestored&&!draw.receipt.stateMayBeDirty&&before.Same(d.p));
                    };
                    if(raster.desktop){
                        assert(owner.PrepareManagedMono(&d,AcMenuVariant(native),lift));
                        submitPass(IsolatedMeshPass::All);
                    }else{
                        submitPass(IsolatedMeshPass::OpaqueOnly);submitPass(IsolatedMeshPass::GlassOnly);
                    }
                    t.seen.full();assert(t.seen.dials==DashboardBothNeedles&&t.seen.tri==274&&t.seen.gear==unsigned(gear));
                }
                ++frames;
            }
            assert(frames==6&&reads==1);
        }
        owner.OnDeviceReset();for(auto& r:d.staged)assert(!r.refs&&!r.locked);
        assert(fs::file_size(panel)==beforeBytes);
    };
    for(auto version:{5u,6u})for(bool skin:{false,true})for(bool gear:{false,true}) {
        Shape body(version);save(panel,body.b);submit(skin,gear,body);
    }
    assert(passes==48);
    std::cout<<"SYNTHETIC_WHOLECAR_PASS 8 configurations, "<<passes<<" mock view submissions, "
             <<calls<<" mesh calls; per view: 17 tags, 228 vertices, 274 triangles + optional digit;"
             <<" dimensions 1.91 x 1.20 x 4.44 m; floor lift .035m\n";
    const auto priorCalls=calls;
    for(auto version:{5u,6u}){
        Shape body(version);
        const auto bytes=saveLarge(panel,body);
        assert(bytes>134217728u);
        submit(version==6,version==6,body);
        std::cout<<"KN5_LARGE_ACCEPTED version="<<version<<" bytes="<<bytes<<" views=6\n";
        selectedSkin=nullptr;
        // Each negative case remains >128 MiB with a plausible v5/v6 header.
        // Verify the worker reports the structural cause and no other LOD is read.
        std::ofstream(panel,std::ios::binary|std::ios::app).put('x');
        refuse("KN5_TRAILING_DATA");
        fs::resize_file(panel,bytes-1u);
        refuse("KN5_TRUNCATED");
        std::fstream badLength(panel,std::ios::binary|std::ios::in|std::ios::out);
        const auto at=body.textures+4u+8u+std::string("Optional_0.dds").size();
        badLength.seekp(static_cast<std::streamoff>(at));
        badLength.write("\xff\xff\xff\xff",4);badLength.close();assert(badLength.good());
        refuse("KN5_TRUNCATED");
    }
    assert(passes==60u&&calls-priorCalls==66u);
    const auto selectedBytes=saveSelected4K(panel,sample);
    assert(selectedBytes>134217728u);
    submit(false,false,sample,true);
    assert(passes==66u&&calls-priorCalls==96u);
    std::cout<<"KN5_4K_SELECTED_ACCEPTED bytes="<<selectedBytes<<" two 4096x4096 ARGB32 maps, all views verified\n";
    Shape cabinOnly(5,false);save(panel,cabinOnly.b);refuse("KN5_NO_EXTERIOR_BODY");
    for(unsigned version:{5u,6u}){
        Shape car(version,true,true);
        // Both active sibling orders. Keep the HR cabin and suppress LR only.
        if(version==6){
            auto find=[&](const std::string& id){
                auto it=std::search(car.b.begin()+car.root,car.b.end(),id.begin(),id.end());
                assert(it!=car.b.end());return it-8;
            };
            std::rotate(find("COCKPIT_HR"),find("COCKPIT_LR"),find("OPTIONAL_INVISIBLE"));
        }
        embedded(car,0,samplePng());save(panel,car.b);
        submit(false,true,car,false,true);
    }
    assert(passes==78u);
    // Same complete synthetic body, not a private car. Exercise the selected
    // model's actual admission and material paths through the mock device.
    const auto analog=dir/"data"/"analog_instruments.ini";
    for(unsigned mask:{1u,2u,3u}){
        std::ofstream(analog)<<"[SPEED_INDICATOR]\n"<<((mask&1)?"LUT=(0=0|50=30|50=40)":"STEP=0.8")
            <<"\n[RPM_INDICATOR]\n"<<((mask&2)?"STEP=0.15":"STEP=0.03")<<"\n";
        save(panel,sample.b);
        submit(mask==1,mask!=3,sample,false,false,DashboardBothNeedles^mask);
    }
    assert(passes==96u);
    selectedSkin=nullptr;
    save(panel,cabinOnly.b);refuse("KN5_NO_EXTERIOR_BODY");
    save(panel,sample.b);
    std::ofstream(dir/"data"/"digital_instruments.ini")<<"[ITEM_0]\nTYPE=GEAR\nPARENT=BAD\n";
    refuse("KN5_GEAR_PARENT_MISSING");
    std::ofstream(analog)<<sample.analog;
    submit(false,false,sample);
    assert(passes==102u);
    std::ofstream(analog)<<"[SPEED_INDICATOR]\nLUT=(200=100|0=10|100=40|100=40)\n[RPM_INDICATOR]\nLUT=Dial.lut\n";
    std::ofstream(dir/"data"/"Dial.lut")<<"3000|50\n3000|50\n7500|140\n0|20\n";
    for(bool tuned:{false,true})submit(tuned,tuned,sample,false,false,DashboardBothNeedles,true);
    assert(passes==114u);
    // Simulated stock and tuned F50 selection with both repaired dials. Each
    // runs six telemetry samples through managed mono and both stereo eyes.
    for(bool omit:{false,true}){
        auto car=sample;
        car.digital="[ITEM_0]\nTYPE=GEAR\nPARENT=DISPLAY_DATA\n";
        car.digital+=omit?"POSITION=0,0.03\nCOLOR=255,128,24\n":"POSITION=0,0.03,0\nCOLOR=255,128,24,255\n";
        submit(omit,!omit,car,false,false,DashboardBothNeedles,true,omit);
    }
    assert(passes==126u);
    std::cout<<"AC_GEAR_VECTOR_SUBMISSION_PASS extended RGB and short position; 12 mono + 24 stereo eye samples, both dials\n";
    std::cout<<"AC_LIVE_DIAL_MATRIX_PASS 12 mono+24 stereo eye draws; 72 actual dial matrices, 17 body tags, endpoints and interpolation\n";
    std::cout<<"AC_STATIC_GAUGE_SUBMISSION_PASS 18 degraded + 6 live views; telemetry, gear and body gates preserved\n";
    std::cout<<"AC_PNG_CABIN_SUBMISSION_PASS 2 cars, 12 views, HR both orders, PNG paint, dials, gear, state restore\n";
    std::cout<<"AC_LARGE_KN5_SUBMISSION_PASS 3 full cars, 18 mock views, 96 mesh calls, "
             <<"6 fail-closed probes; synthetic only, not Windows/Quest runtime\n";
}
}
