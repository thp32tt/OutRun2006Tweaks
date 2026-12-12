// Entirely synthetic, contains no game or mod assets. No assert/NDEBUG dependency.
#include "../src/vr/game/external_car_kn5.hpp"
#include "../src/vr/game/external_car_mesh_batch.hpp"
#include <iostream>
#include <limits>

using namespace OutRunVR::DinoSidecar;
namespace {
using Bytes=std::vector<std::uint8_t>;
using Mat=std::array<float,16>;
constexpr Mat Identity{{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
void set(Bytes& b,std::size_t p,unsigned u) {
    for(unsigned i=0;i<4;++i)b.at(p+i)=static_cast<std::uint8_t>(u>>(8*i));
}
void put(Bytes& b,unsigned u) {b.resize(b.size()+4);set(b,b.size()-4,u);}
void real(Bytes& b,float f) {
    unsigned u=0;std::memcpy(&u,&f,4);put(b,u);
}
void name(Bytes& b,const std::string& s) {
    put(b,static_cast<unsigned>(s.size()));b.insert(b.end(),s.begin(),s.end());
}
void transform(Bytes& b,const std::string& s,unsigned children,Mat m=Identity,bool active=true) {
    put(b,1);name(b,s);put(b,children);b.push_back(active?1:0);
    for(float f:m)real(b,f);
}
void material(Bytes& b,const char* id,const char* shader,const char* picture) {
    name(b,id);name(b,shader);b.push_back(0);b.push_back(0);put(b,0);
    put(b,1);name(b,"ksDiffuse");
    for(int k=0;k<10;++k)real(b,k==0?0.5f:0.f);
    put(b,picture?2:0);
    if(picture) {
        name(b,"txDiffuse");put(b,0);name(b,picture);
        name(b,"txMaps");put(b,3);name(b,"not_an_orm.dds");
    }
}
struct Offsets {std::size_t kind,visible,count,vertices,indices,material,renderable;};
Offsets triangle(Bytes& b,const char* id,unsigned mat,bool skin=false) {
    Offsets o{};
    o.kind=b.size();put(b,skin?3:2);name(b,id);put(b,0);
    b.push_back(1);b.push_back(1);o.visible=b.size();b.push_back(1);b.push_back(0);
    if(skin){put(b,1);name(b,"bone");for(float f:Identity)real(b,f);}
    o.count=b.size();put(b,3);o.vertices=b.size();
    for(int i=0;i<3;++i) {
        real(b,i==1?1.f:0.f);real(b,i==2?1.f:0.f);real(b,0.f);
        real(b,1);real(b,1);real(b,0);real(b,0.25f);real(b,0.75f);
        real(b,0);real(b,1);real(b,0);
        if(skin)for(int k=0;k<8;++k)real(b,k==0?1.f:0.f);
    }
    put(b,3);o.indices=b.size();b.insert(b.end(),{0,0,1,0,2,0});
    o.material=b.size();put(b,mat);put(b,0);real(b,0);real(b,60);
    if(!skin) {
        real(b,0);real(b,0);real(b,0);real(b,1);
        o.renderable=b.size();b.push_back(1);
    }
    return o;
}
struct Fixture {
    Bytes b{'s','c','6','9','6','9'};
    std::size_t textures=0,dds=0,root=0,child=0;
    Offsets body{},glass{},hidden{};
    explicit Fixture(unsigned version=6,bool mirrored=false,bool skin=false,
                     const char* picture="Car.dds",const char* screen="ksWindscreen",
                     const char* windowPicture=nullptr) {
        put(b,version);if(version==6)put(b,0);
        textures=b.size();put(b,1);put(b,1);name(b,"CAR.DDS");put(b,136);
        dds=b.size();b.resize(dds+136);std::memcpy(b.data()+dds,"DDS ",4);
        set(b,dds+4,124);set(b,dds+8,0xA1007u);set(b,dds+12,4);set(b,dds+16,4);
        set(b,dds+20,8);set(b,dds+28,1);set(b,dds+76,32);set(b,dds+80,4);
        set(b,dds+84,0x31545844u);set(b,dds+108,0x1000u);b[dds+128]=0x55;
        put(b,2);material(b,"body","ksPerPixelMultiMap",picture);
        material(b,"pane",screen,windowPicture);
        Mat m=Identity;m[0]=mirrored?-2.f:2.f;m[14]=1.5f;
        root=b.size();transform(b,"Root",3,m);
        m=Identity;m[12]=0.25f;child=b.size();transform(b,"COCKPIT_HR",1,m);
        body=triangle(b,"Panels",0,skin);
        glass=triangle(b,"Front",1);
        transform(b,"COCKPIT_LR",1,Identity,false);
        hidden=triangle(b,"Inactive",0,true);
    }
};
unsigned checks=0;
#define CHECK(expr) do {++checks;if(!(expr)){std::cerr<<"FAIL line "<<__LINE__<<": " #expr " ("<<why<<")\n";return 1;}}while(0)
}

int main() {
    std::string why="old error";
    Model m;
    for(unsigned version:{5u,6u})for(bool mirror:{false,true}) {
        const Fixture f(version,mirror);
        const auto original=f.b;
        CHECK(ParseExternalKn5(f.b.data(),f.b.size(),m,why));
        CHECK(why.empty() && f.b==original);
        CHECK(m.highQuality && !m.pbrEnabled && !m.dashboardEnabled);
        CHECK(m.pbrMaterials.empty() && m.dashboardBindings.empty());
        CHECK(m.meshes.size()==2 && m.vertices==6 && m.triangles==2);
        CHECK(!IsExternalGlassMesh(m.meshes[0]) && IsExternalGlassMesh(m.meshes[1]));
        CHECK(m.meshes[1].name.compare(0,10,"EXT_GLASS_")==0);
        CHECK(m.textures.size()==2);
        const auto& paint=m.textures.at(m.meshes[0].material);
        CHECK(paint.format==TextureFormat::DXT1 && paint.dds.at(128)==0x55);
        const auto& pane=m.textures.at(m.meshes[1].material);
        CHECK(pane.format==TextureFormat::ARGB32 && pane.dds.at(131)>0 && pane.dds.at(131)<32);
        const auto& mesh=m.meshes[0];
        CHECK(!mesh.index32 && mesh.indices.size()==3 && mesh.indices[0]==0);
        CHECK(mesh.indices[1]==(mirror?2u:1u) && mesh.indices[2]==(mirror?1u:2u));
        const auto& p=mesh.vertices[0];
        CHECK(p.x==(mirror?0.5f:-0.5f) && p.y==0.f && p.z==-1.5f);
        CHECK(std::abs(p.nx-(mirror?1.f:-1.f)/std::sqrt(5.f))<1e-5f);
        CHECK(std::abs(p.ny-2.f/std::sqrt(5.f))<1e-5f && p.nz==0.f);
        CHECK(p.u==0.25f && p.v==0.75f);
        CHECK(BatchExternalOpaqueMeshes(m)==0 && DeduplicateExternalVertices(m)==0);
    }
    const Fixture f;
    auto rejected=[&](const std::uint8_t* data,std::size_t size) {
        why.clear();
        return !ParseExternalKn5(data,size,m,why) && !why.empty() &&
            m.meshes.size()==2 && m.vertices==6 && m.textures.size()==2 &&
            m.textures.front().dds.at(128)==0x55;
    };
    auto bad=[&](const Bytes& b){return rejected(b.data(),b.size());};
    auto mutate=[&](std::size_t pos,unsigned value) {
        Bytes b=f.b;set(b,pos,value);return bad(b);
    };
    CHECK(rejected(nullptr,f.b.size()));
    CHECK(rejected(f.b.data(),MaxSidecarBytes+1));
    for(std::size_t n=0;n<f.b.size();++n)CHECK(rejected(f.b.data(),n));
    CHECK(mutate(0,0));CHECK(mutate(6,7));CHECK(mutate(6,4));
    CHECK(mutate(f.textures,0xffffffffu));CHECK(mutate(f.textures+8,0xffffffffu));
    CHECK(mutate(f.dds-4,0xffffffffu));CHECK(mutate(f.dds+84,0x30315844u));
    CHECK(mutate(f.dds+12,4096));CHECK(mutate(f.dds+112,0x200));
    CHECK(mutate(f.root,4));CHECK(mutate(f.root+12,0xffffffffu));
    CHECK(mutate(f.root+17,0));CHECK(mutate(f.root+17+12,0x3f800000u));
    CHECK(mutate(f.root+17+56,0x7f800000u));
    CHECK(mutate(f.body.kind,77));CHECK(mutate(f.body.count,0xffffffffu));
    CHECK(mutate(f.body.vertices,0x7fc00000u));CHECK(mutate(f.body.vertices+24,0x7f800000u));
    CHECK(mutate(f.body.indices-4,0xffffffffu));CHECK(mutate(f.body.indices-4,2));
    CHECK(mutate(f.body.indices,3));CHECK(mutate(f.body.indices,0));
    CHECK(mutate(f.body.material,2));CHECK(mutate(f.hidden.indices,32));
    for(auto offset:{f.body.visible,f.body.renderable,f.glass.visible,f.glass.renderable}) {
        Bytes b=f.b;b[offset]=0;CHECK(bad(b));
    }
    CHECK(bad(Fixture(5,false,true).b));
    CHECK(bad(Fixture(6,false,false,"missing.dds").b));
    CHECK(bad(Fixture(6,false,false,"Car.dds","ksPerPixel").b));
    Bytes b=f.b;b.push_back(0);CHECK(bad(b));
    b.resize(f.root);
    for(unsigned i=0;i<100;++i)transform(b,"deep",1);
    b.insert(b.end(),f.b.begin()+static_cast<std::ptrdiff_t>(f.root),f.b.end());
    CHECK(bad(b));
    // AC inner glass can be a luminance + alpha DDS, not a D3D9
    // albedo. Accept only the checked glass envelope and use the swatch.
    auto luminance=[](Fixture& a) {
        const auto d=a.dds;
        set(a.b,d+8,0x2100fu);set(a.b,d+16,2);set(a.b,d+12,2);set(a.b,d+20,4);
        set(a.b,d+80,0x20001u);set(a.b,d+84,0);set(a.b,d+88,16);
        set(a.b,d+92,0xff);set(a.b,d+104,0xff00);
    };
    Fixture la(6,false,false,nullptr,"ksWindscreen","Car.dds");
    luminance(la);
    Model extra;
    CHECK(ParseExternalKn5(la.b.data(),la.b.size(),extra,why));
    CHECK(extra.textures.at(extra.meshes[1].material).dds.at(131)==10);
    Fixture invalid=f;luminance(invalid);
    CHECK(bad(invalid.b)); // never supported as an opaque colour map
    for(auto offset:{12u,16u,20u,28u,76u,80u,88u,92u,104u}) {
        b=la.b;set(b,la.dds+offset,0);CHECK(bad(b));
    }
    b=la.b;set(b,la.dds+112,0x200);CHECK(bad(b));
    b=la.b;set(b,la.dds+28,2);CHECK(bad(b));
    b=la.b;set(b,la.dds+12,4);CHECK(bad(b));
    b=la.b;set(b,la.dds+8,0x100fu);set(b,la.dds+28,0);
    CHECK(ParseExternalKn5(b.data(),b.size(),extra,why));

    // DDSD_MIPMAPCOUNT absent: exactly one level may omit the count.
    b=f.b;set(b,f.dds+8,0x1007u);set(b,f.dds+28,0);
    const auto original=b;
    CHECK(ParseExternalKn5(b.data(),b.size(),extra,why));
    CHECK(b==original && extra.textures.front().mips==1);
    CHECK(U32(extra.textures.front().dds.data()+28)==1);
    CHECK(mutate(f.dds+28,0)); // explicit count flag with zero
    b=original;set(b,f.dds+16,8);CHECK(bad(b));
    b=original;b.insert(b.begin()+static_cast<std::ptrdiff_t>(f.dds+136),0);
    set(b,f.dds-4,137);CHECK(bad(b));
    std::cout<<"KN5 parser: "<<checks<<" checks, including "<<f.b.size()<<" truncations\n";
    return 0;
}
