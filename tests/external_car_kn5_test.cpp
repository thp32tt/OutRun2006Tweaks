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
struct GaugeFixture : Fixture {
    std::string analog="[SPEED_INDICATOR]\nOBJECT_NAME=ARROW_SPEED\nZERO=0\nSTEP=0.8\n"
                       "[RPM_INDICATOR]\nOBJECT_NAME=ARROW_RPM\nZERO=-3\nSTEP=0.03\n";
    std::string digital="[ITEM_0]\nTYPE=GEAR\nPARENT=DISPLAY_DATA\nPOSITION=0,0.03,0\n"
                        "SIZE=0.024\nALIGN=CENTER\nCOLOR=255,128,24\nFONT=CarFont\n";
    std::size_t speedRoot=0,rpmRoot=0;
    Offsets speed{},rpm{};
    explicit GaugeFixture(unsigned version=6,bool split=false):Fixture(version) {
        set(b,root+12,4);
        Mat m=Identity;
        m[12]=0.125f;m[13]=0.5f;m[14]=0.25f;
        transform(b,"InstrumentCluster",3,m);
        m=Identity;m[12]=0.125f;m[14]=0.125f;
        speedRoot=b.size();transform(b,"ARROW_SPEED",split?2:1,m);
        transform(b,"SpeedGroup",1);
        speed=triangle(b,"Arrow_A",0);
        if(split)triangle(b,"Arrow_B",0);
        m=Identity;m[5]=0.8f;m[6]=-0.6f;m[9]=0.6f;m[10]=0.8f;
        rpmRoot=b.size();transform(b,"ARROW_RPM",1,m);
        rpm=triangle(b,"Arrow_C",0);
        transform(b,"DISPLAY_DATA",0);
    }
};
// 8x8 BC2: four blocks then one each for the 4x4, 2x2 and 1x1 mips.
// Supply a real explicit-alpha payload rather than relabelling a DXT1 block.
[[maybe_unused]] inline void useDxt3(Fixture& f) {
    auto& b=f.b;
    const auto d=f.dds;
    b.insert(b.begin()+static_cast<std::ptrdiff_t>(d+136),104,0);
    set(b,d-4,240);set(b,d+12,8);set(b,d+16,8);set(b,d+20,64);
    set(b,d+28,4);set(b,d+84,0x33545844u);set(b,d+108,0x401008u);
    for(unsigned i=0;i<112;++i)b[d+128+i]=static_cast<std::uint8_t>(i+1);
}
// Real named maps and A8L8 window, shared paint texture but distinct cutout
// material on the badge. The original Fixture intentionally has a dangling
// txMaps reference and exercises the older diffuse-only, fixed-function API.
struct VisualFixture : GaugeFixture {
    struct Coverage {std::uint8_t blend;bool tested;float ref;};
    explicit VisualFixture(unsigned version=6,const char* normal="Base_N.dds",
                           const char* extra="txIgnore",bool detail=true,
                           const Coverage* coverage=nullptr):GaugeFixture(version) {
        Bytes geometry(b.begin()+static_cast<std::ptrdiff_t>(root),b.end());
        set(geometry,12,6); // two further root children after the instrument cluster
        triangle(geometry,"Badge",2);
        const auto decal=triangle(geometry,"TranslucentBadge",2);
        geometry[decal.visible+1]=1;
        const Bytes base(b.begin()+static_cast<std::ptrdiff_t>(dds),
                         b.begin()+static_cast<std::ptrdiff_t>(dds+136));
        b.resize(textures);put(b,5);
        auto picture=[&](const char* id,Bytes image) {
            put(b,1);name(b,id);put(b,static_cast<unsigned>(image.size()));
            b.insert(b.end(),image.begin(),image.end());
        };
        picture("CAR.DDS",base);
        auto image=base;image[128]=0x22;picture("Base_N.dds",image);
        image[128]=0x33;picture("Packed.dds",image);
        image[128]=0x44;picture("Fine.dds",image);
        image=base;set(image,8,0x2100fu);set(image,16,2);set(image,12,2);
        set(image,20,4);set(image,80,0x20001u);set(image,84,0);set(image,88,16);
        set(image,92,0xff);set(image,104,0xff00);set(image,128,0xffa50612);
        set(image,132,0x56ef3448);picture("INSIDE.DDS",image);
        put(b,3);
        auto prop=[&](const char* key,float v) {
            name(b,key);real(b,v);for(int j=1;j<10;++j)real(b,0.f);
        };
        auto slot=[&](const char* key,unsigned reg,const char* pic) {
            name(b,key);put(b,reg);name(b,pic);
        };
        name(b,"Paint");name(b,"ksPerPixelMultiMap");b.push_back(0);b.push_back(0);put(b,0);
        put(b,4);prop("ksSpecular",.75f);prop("useDetail",detail?1.f:0.f);
        prop("detailUVMultiplier",7.f);name(b,"ksEmissive");
        for(float f:{0.f,1.f,2.f,.1f,.2f,.3f,.4f,.5f,.6f,0.f})real(b,f);
        put(b,5);slot("txDiffuse",0,"car.dds");slot("txNormal",1,normal);
        slot("txMaps",2,"Packed.dds");slot("txDetail",3,"Fine.dds");
        slot(extra,5,"unused.dds");
        name(b,"Pane");name(b,"ksWindscreen");b.push_back(1);b.push_back(0);put(b,0);
        put(b,1);prop("ksAlphaRef",.25f);put(b,1);slot("txDiffuse",0,"inside.dds");
        name(b,"Badge");name(b,"ksPerPixel");
        b.push_back(coverage?coverage->blend:2);b.push_back(coverage&&coverage->tested);put(b,0);
        put(b,coverage?2:1);prop("ksSpecular",.125f);
        if(coverage)prop("ksAlphaRef",coverage->ref);
        put(b,1);slot("txDiffuse",0,"Car.DDS");
        root=b.size();b.insert(b.end(),geometry.begin(),geometry.end());
    }
};
// Synthetic RGBA, PNG rows in top-to-bottom order. Pixel i is
// (10+i,20+i,30+i,40+i). The 2x2 image is smaller than a DDS header.
[[maybe_unused]] inline Bytes samplePng(unsigned edge=2,bool opaque=false) {
    if(opaque)return {
        137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,2,0,0,
        0,2,8,6,0,0,0,114,182,13,36,0,0,0,26,73,68,65,84,120,156,99,
        224,18,145,251,207,45,42,255,159,129,71,76,225,63,175,184,226,127,0,38,245,4,
        255,239,70,219,222,0,0,0,0,73,69,78,68,174,66,96,130};
    if(edge==8)return {
        137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,8,0,0,
        0,8,8,6,0,0,0,196,15,190,139,0,0,0,170,73,68,65,84,120,156,13,
        202,69,66,2,80,0,64,193,191,166,187,91,26,165,27,164,187,67,64,186,225,254,
        55,224,205,122,132,68,231,8,74,245,206,144,204,224,10,203,141,238,136,194,228,249,
        86,154,191,126,84,22,111,84,109,245,197,132,198,230,143,107,237,129,4,47,201,75,
        241,210,188,12,47,203,203,9,98,158,88,224,21,121,37,94,153,247,203,171,240,170,
        130,88,35,214,121,13,94,147,215,226,181,121,29,94,87,16,123,196,62,111,192,27,
        242,70,188,49,111,194,155,10,226,140,56,231,45,120,75,222,31,111,197,91,243,54,
        130,248,79,220,242,118,188,61,239,192,59,242,78,188,179,32,94,136,87,222,141,119,
        231,61,120,79,222,139,247,254,0,152,225,56,129,46,40,118,184,0,0,0,0,73,
        69,78,68,174,66,96,130};
    return {
        137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,2,0,0,
        0,2,8,6,0,0,0,114,182,13,36,0,0,0,26,73,68,65,84,120,156,99,
        224,18,145,211,224,22,149,215,100,224,17,83,208,226,21,87,212,6,0,13,218,1,
        169,106,244,237,8,0,0,0,0,73,69,78,68,174,66,96,130};
}
[[maybe_unused]] inline void embedded(VisualFixture& f,unsigned slot,const Bytes& png) {
    // Preserve the length of each key, including references of mixed case.
    const std::string key=slot==0?"car.dds":slot==3?"fine.dds":"inside.dds";
    std::string repl=key;repl.replace(repl.size()-3,3,"png");
    auto& b=f.b;
    for(std::size_t i=0;i+key.size()<=b.size();++i) {
        if(!std::equal(key.begin(),key.end(),b.begin()+i,[](char c,std::uint8_t v){
            return c==(v>='A'&&v<='Z'?v+32:v);
        }))continue;
        std::copy(repl.begin(),repl.end(),b.begin()+i);
    }
    auto pos=f.textures+4u;
    for(unsigned i=0;i<slot;++i){
        pos+=8u+U32(b.data()+pos+4);
        pos+=4u+U32(b.data()+pos);
    }
    pos+=8u+U32(b.data()+pos+4);
    const auto previous=U32(b.data()+pos);
    set(b,pos,static_cast<unsigned>(png.size()));pos+=4;
    b.erase(b.begin()+pos,b.begin()+pos+previous);
    b.insert(b.begin()+pos,png.begin(),png.end());
}
// Synthetic 2x2 + 1x1. X (unused) has deliberately non-opaque values.
// Byte order, not the filename, determines the four little-endian masks.
[[maybe_unused]] inline Bytes masked32(bool redFirst,bool alpha){
    Bytes image(128);std::memcpy(image.data(),"DDS ",4);
    set(image,4,124);set(image,8,0x2100f);set(image,12,2);set(image,16,2);
    set(image,20,8);set(image,28,2);set(image,76,32);set(image,80,alpha?0x41:0x40);
    set(image,88,32);set(image,92,redFirst?0xff:0xff0000);set(image,96,0xff00);
    set(image,100,redFirst?0xff0000:0xff);set(image,104,alpha?0xff000000u:0u);
    set(image,108,0x401008);
    for(unsigned i=0;i<5;++i){
        image.push_back(std::uint8_t((redFirst?10:30)+i));image.push_back(std::uint8_t(20+i));
        image.push_back(std::uint8_t((redFirst?30:10)+i));image.push_back(std::uint8_t(40+i));
    }
    return image;
}
unsigned checks=0;
#define CHECK(expr) do {++checks;if(!(expr)){std::cerr<<"FAIL line "<<__LINE__<<": " #expr " ("<<why<<")\n";return 1;}}while(0)
// A lever is a cosmetic omission, never a guess about the pose of arbitrary weighted meshes.
int shiftPartChecks(std::string& why) {
    struct Part {std::size_t weights,indices,boneMatrix,visible;};
    auto add=[](VisualFixture& f,const char* mesh,const char* boneA="BONE_SHIFT_1",
                const char* boneB="BONE_SHIFT_2",unsigned materialId=0,float span=.10f,
                unsigned children=0)->Part{
        auto& b=f.b;auto k=U32(b.data()+f.root+12);set(b,f.root+12,k+1);
        put(b,3);name(b,mesh);put(b,children);b.push_back(1);b.push_back(1);
        const auto visible=b.size();b.push_back(1);b.push_back(0);put(b,2);
        name(b,boneA);const auto matrix=b.size();for(float x:Identity)real(b,x);
        name(b,boneB);for(float x:Identity)real(b,x);
        put(b,3);auto first=b.size();
        for(unsigned i=0;i<3;++i){
            real(b,i==1?span:0.f);real(b,i==2?.05f:0.f);real(b,0.f);
            for(float x:{0.f,1.f,0.f,.5f,.5f,0.f,0.f,1.f})real(b,x);
            for(float x:{.5f,.5f,0.f,0.f,0.f,1.f,-1.f,-1.f})real(b,x);
        }
        put(b,3);auto ib=b.size();b.insert(b.end(),{0,0,1,0,2,0});
        put(b,materialId);put(b,0);real(b,0);real(b,60);
        if(children)transform(b,"unexpected",0);
        return {first+44,ib,matrix,visible};
    };
    Model result;
    const auto read=[&](const VisualFixture& f){
        return ParseExternalKn5Visual(f.b.data(),f.b.size(),result,why,{{"analog_instruments.ini",f.analog}});
    };
    for(unsigned version:{5u,6u}){
        VisualFixture f(version);add(f,"GEO_SHIFT_SUB0");add(f,"GEO_SHIFT_SUB1");
        CHECK(read(f));
        CHECK(result.meshes.size()==6 && result.dashboardBindings.size()==2 && result.acSkippedShiftParts==2);
        VisualFixture boot(version);add(boot,"Guaina_Cambio","Rig_A","Rig_B");
        CHECK(read(boot) && result.meshes.size()==6 && result.acSkippedShiftParts==1);
    }
    auto rejected=[&](const VisualFixture& f,const char* reason){
        return !read(f) && why.find(reason)==0 && result.meshes.size()==6 && result.acSkippedShiftParts==1;
    };
    for(const auto* other:{"gear","shift","GEO_SHIFT_SUB01","GEO_SHIFT_SUB0_SHELL","ClothDriver","Steer_HR"}) {
        VisualFixture f;add(f,other);
        CHECK(rejected(f,"KN5_VISIBLE_SKINNED_MESH"));
    }
    for(unsigned kind=0;kind<13;++kind){
        VisualFixture f;
        const auto o=add(f,"GEO_SHIFT_SUB0","BONE_SHIFT_1",kind==0?"AnotherRig":"BONE_SHIFT_2",
                         kind==1?1:kind==2?2:0,kind==3?1.25f:.10f,kind==4?1:0);
        if(kind==5)f.b[o.visible+1]=1; // explicitly transparent
        if(kind==6)set(f.b,o.weights,0x7fc00000u);
        if(kind==7)set(f.b,o.weights+16,0x40000000u); // bone index 2 into two bones
        if(kind==8)set(f.b,o.weights,0u); // total weight .5
        if(kind==9)set(f.b,o.boneMatrix,0x7f800000u);
        if(kind==10)add(f,"GEO_SHIFT_SUB0");
        if(kind==11)set(f.b,o.indices,7);
        if(kind==12){
            // Move the real speed needle's name to its ancestor, so this exact
            // cosmetic leaf is now the sole candidate for an authored gauge.
            const std::string before="ARROW_SPEED",after="OTHER_SPEED";
            auto needle=std::search(f.b.begin()+static_cast<std::ptrdiff_t>(f.root),f.b.end(),before.begin(),before.end());
            CHECK(needle!=f.b.end());std::copy(after.begin(),after.end(),needle);
            // Derive the skinned node's exact start from its length-prefixed name, not offsets in another fixture.
            const std::string rawName="GEO_SHIFT_SUB0";
            auto at=std::search(f.b.begin()+static_cast<std::ptrdiff_t>(f.root),f.b.end(),rawName.begin(),rawName.end());
            CHECK(at!=f.b.end());Bytes parent;transform(parent,"ARROW_SPEED",1);f.b.insert(at-8,parent.begin(),parent.end());
        }
        CHECK(rejected(f,kind==11?"KN5_INDEX":"KN5_SHIFT_ACCESSORY_NOT_OMITTABLE"));
    }
    // Hidden extras aren't reported and do not affect the old, non-visual route.
    VisualFixture hidden;auto o=add(hidden,"GEO_SHIFT_SUB0");hidden.b[o.visible]=0;
    CHECK(read(hidden) && result.acSkippedShiftParts==0);
    hidden.b[o.visible]=1;
    CHECK(!ParseExternalKn5(hidden.b.data(),hidden.b.size(),result,why) && why=="KN5_VISIBLE_SKINNED_MESH");
    return 0;
}
int mirrorChecks(std::string& why) {
    Model result;
    auto read=[&](const char* mat,const char* shader,const char* mesh,float width,bool admitRealPane=true,bool admitBody=true){
        VisualFixture f;
        const auto first=f.root;
        Bytes added;
        name(added,mat);name(added,shader);added.push_back(0);added.push_back(0);put(added,0);
        put(added,0);put(added,1);name(added,"txDiffuse");put(added,0);name(added,"car.dds");
        f.b.insert(f.b.begin()+static_cast<std::ptrdiff_t>(first),added.begin(),added.end());
        f.root+=added.size();
        const auto materialCount=f.dds+136u;
        // Skip four further named DDS entries to reach the existing material table.
        auto at=materialCount;
        for(unsigned j=0;j<4;++j){at+=4;at+=4+U32(f.b.data()+at);at+=4+U32(f.b.data()+at);}
        set(f.b,at,4);
        set(f.b,f.root+12,7);
        const auto panel=triangle(f.b,mesh,3);
        auto bits=[](float v){unsigned u=0;std::memcpy(&u,&v,4);return u;};
        set(f.b,panel.vertices+44,bits(width));
        set(f.b,panel.vertices+2*44+4,bits(.08f));
        auto hide=[&](std::string_view label){
            const auto it=std::search(f.b.begin()+static_cast<std::ptrdiff_t>(f.root),
                                      f.b.end(),label.begin(),label.end());
            if(it==f.b.end())return false;
            *(it+static_cast<std::ptrdiff_t>(label.size())+4+1+1)=0;
            return true;
        };
        if(!admitRealPane && !hide("Front"))return false;
        if(!admitBody && (!hide("Panels") || !hide("Badge")))return false;
        return ParseExternalKn5Visual(f.b.data(),f.b.size(),result,why,{{"analog_instruments.ini",f.analog}});
    };
    CHECK(read("GLOBAL_Specchio","ksPerPixelReflection","Mirror_Glass",.16f));
    CHECK(!IsExternalGlassMesh(result.meshes.back()) && !result.acMaterials.at(result.meshes.back().material).blended);
    CHECK(!read("GLOBAL_Specchio","ksPerPixelReflection","Mirror_Glass",.16f,false) && why=="KN5_NO_WINDOW");
    CHECK(!read("GLOBAL_Specchio","ksPerPixelReflection","Mirror_Glass",.16f,true,false) && why=="KN5_NO_OPAQUE_BODY");
    CHECK(!read("unknown","ksPerPixelReflection","Mirror_Glass",.16f) && why=="KN5_VISUAL_WINDOW_FULLY_OPAQUE");
    CHECK(!read("GLOBAL_Specchio","ksWindscreen","Mirror_Glass",.16f) && why=="KN5_VISUAL_WINDOW_FULLY_OPAQUE");
    CHECK(!read("GLOBAL_Specchio","ksPerPixelReflection","Windscreen_Mirror_Glass",.16f) && why=="KN5_VISUAL_WINDOW_FULLY_OPAQUE");
    CHECK(!read("GLOBAL_Specchio","ksPerPixelReflection","Mirror_Glass",.9f) && why=="KN5_VISUAL_WINDOW_FULLY_OPAQUE");
    return 0;
}
int subBlockChecks(std::string& why) {
    const VisualFixture src;
    const Kn5DataFiles live{{"analog_instruments.ini",src.analog}};
    Model result;
    auto parse=[&](const char* key,const Bytes& dds){
        return ParseExternalKn5Visual(src.b.data(),src.b.size(),result,why,live,
            [&](std::string_view ref,Bytes& out,std::string&){
                if(ref!=key)return Kn5OverrideResult::Missing;
                out=dds;return Kn5OverrideResult::Found;
            });
    };
    auto selected=[&](unsigned material)->const Texture& {
        return result.textures.at(result.acMaterials.at(material).diffuse);
    };
    const Bytes base(src.b.begin()+src.dds,src.b.begin()+src.dds+136);
    auto bc=base;
    set(bc,12,2);set(bc,16,2);set(bc,28,2);set(bc,108,0x401008u);
    set(bc,128,0x07e0f800u);set(bc,132,0x0e04u);
    put(bc,0x001ff800u);put(bc,1);
    CHECK(parse("car.dds",bc));
    const auto& body=selected(0);
    CHECK(body.format==TextureFormat::ARGB32&&body.mips==2&&body.dds.size()==148);
    Texture roundtrip;
    CHECK(ParseDds(body.dds.data(),body.dds.size(),roundtrip,false));
    const unsigned expected[]={0xffff0000,0xff00ff00,0xffaa5500,0xff55aa00,0xff0000ff};
    for(unsigned i=0;i<5;++i)CHECK(U32(body.dds.data()+128+4*i)==expected[i]);
    // Existing non-manager readers and ordinary 4x4 top levels stay compressed.
    CHECK(ParseDds(bc.data(),bc.size(),roundtrip,false,DdsSource::Kn5)&&roundtrip.dds==bc);
    bool capped=false;
    try{(void)Kn5Detail::ExpandShortBc(roundtrip,body.dds.size()-1);}
    catch(const Kn5Detail::Rejection& e){capped=e.reason=="KN5_GPU_LIMIT";}
    CHECK(capped);
    CHECK(ParseDds(bc.data(),bc.size(),roundtrip,false)&&roundtrip.dds==bc);
    set(bc,12,4);set(bc,16,4);
    CHECK(parse("car.dds",bc)&&selected(0).format==TextureFormat::DXT1&&selected(0).dds==bc);
    // A 1x1 pane cannot pass on the strength of transparent block padding.
    bc=base;set(bc,12,1);set(bc,16,1);set(bc,128,0xffff0000);set(bc,132,0xfffffffcu);
    CHECK(!parse("inside.dds",bc)&&why=="KN5_VISUAL_WINDOW_FULLY_OPAQUE");
    bc[132]=255;
    CHECK(parse("inside.dds",bc)&&selected(1).dds.size()==132&&U32(selected(1).dds.data()+128)==0);
    // BC3 always has four colors (even c0<=c1), and two possible alpha palettes.
    bc=base;set(bc,16,2);set(bc,20,16);set(bc,84,0x35545844u);bc.resize(144);
    set(bc,136,0xf800001fu);set(bc,140,0xffffffffu);
    std::uint64_t bits=0;
    for(unsigned i=0;i<8;++i)bits|=std::uint64_t(i)<<(3*(4*(i/2)+i%2));
    for(unsigned j=0;j<6;++j)bc[130+j]=std::uint8_t(bits>>(8*j));
    for(const auto& a:std::array<std::array<unsigned,8>,2>{{{{0,250,50,100,150,200,0,255}},{{210,0,180,150,120,90,60,30}}}}){
        bc[128]=std::uint8_t(a[0]);bc[129]=std::uint8_t(a[1]);
        CHECK(parse("inside.dds",bc)&&selected(1).dds.size()==160);
        for(unsigned i=0;i<8;++i)CHECK(U32(selected(1).dds.data()+128+4*i)==((a[i]<<24)|0xaa0055u));
    }
    bc.pop_back();
    CHECK(!parse("inside.dds",bc)&&why.find("KN5_VISUAL_UNSUPPORTED_DDS")==0);
    CHECK(selected(1).dds.size()==160);
    return 0;
}
int visualRgbChecks(std::string& why) {
    const VisualFixture src;
    const Kn5DataFiles live{{"analog_instruments.ini",src.analog}};
    Model result;
    auto parse=[&](const char* key,const Bytes& dds){
        return ParseExternalKn5Visual(src.b.data(),src.b.size(),result,why,live,
            [&](std::string_view ref,Bytes& out,std::string&){
                if(ref!=key)return Kn5OverrideResult::Missing;
                out=dds;return Kn5OverrideResult::Found;
            });
    };
    for(bool redFirst:{true,false})for(bool alpha:{false,true}){
        const auto input=masked32(redFirst,alpha);
        auto expected=masked32(false,true);
        if(!alpha)for(unsigned i=131;i<expected.size();i+=4)expected[i]=255;
        Texture old;
        if(redFirst||!alpha)CHECK(!ParseDds(input.data(),input.size(),old,false)); // OVC unchanged
        CHECK(parse("car.dds",input));
        const auto& actual=result.textures.at(result.acMaterials.at(0).diffuse);
        CHECK(actual.format==TextureFormat::ARGB32 && actual.mips==2 && actual.dds==expected);
        CHECK(ParseDds(actual.dds.data(),actual.dds.size(),old,false));
        if(alpha){
            CHECK(parse("inside.dds",input));
            CHECK(result.textures.at(result.acMaterials.at(1).diffuse).dds==expected);
        }else{
            CHECK(!parse("inside.dds",input)&&why=="KN5_VISUAL_WINDOW_FULLY_OPAQUE");
            CHECK(result.textures.at(result.acMaterials.at(0).diffuse).dds==expected);
        }
    }
    // No skin selected: the embedded txDiffuse goes through the same path.
    auto b=src.b;
    auto image=masked32(true,true);
    set(b,src.dds-4,static_cast<unsigned>(image.size()));
    b.erase(b.begin()+src.dds,b.begin()+src.dds+136);
    b.insert(b.begin()+src.dds,image.begin(),image.end());
    const auto original=b;
    CHECK(ParseExternalKn5Visual(b.data(),b.size(),result,why,live));
    CHECK(b==original && result.textures.at(result.acMaterials.at(0).diffuse).dds==masked32(false,true));
    // Missing alpha flags, overlapping masks, stray pitch, cubemaps and bad mip sizes remain invalid.
    for(const auto& bad:std::array<std::pair<unsigned,unsigned>,9>{{
            {80,0x40u},{92,0xff00u},{96,0xffu},{100,0xffu},{104,0u},
            {20,12u},{112,0x200u},{28,3u},{8,0xa100fu}}}){
        auto corrupt=image;set(corrupt,bad.first,bad.second);
        CHECK(!parse("car.dds",corrupt)&&why.find("KN5_VISUAL_UNSUPPORTED_DDS")==0);
    }
    image.pop_back();CHECK(!parse("car.dds",image));
    image.push_back(0);image.push_back(0);CHECK(!parse("car.dds",image));
    CHECK(result.textures.at(result.acMaterials.at(0).diffuse).dds==masked32(false,true));
    return 0;
}
int visualChecks(std::string& why) {
    using R=Kn5OverrideResult;
    for(unsigned version:{5u,6u})for(bool digital:{false,true}){
        VisualFixture v(version);
        const auto original=v.b;
        Kn5DataFiles live{{"analog_instruments.ini",v.analog}};
        if(digital)live.emplace("digital_instruments.ini",v.digital);
        Model visual;
        std::map<std::string,unsigned> calls;
        auto observer=[&](std::string_view ref,Bytes&,std::string&){
            ++calls[std::string(ref)];return R::Missing;
        };
        CHECK(ParseExternalKn5Visual(v.b.data(),v.b.size(),visual,why,live,observer));
        CHECK(why.empty() && v.b==original && visual.acVisual && !visual.pbrEnabled);
        CHECK(calls.size()==5 && std::all_of(calls.begin(),calls.end(),
              [](const auto& pair){return pair.second==1;}));
        CHECK(visual.textures.size()==(digital?6u:5u) && visual.acMaterials.size()==(digital?5u:4u));
        CHECK(visual.meshes.size()==(digital?14u:6u) && visual.dashboardBindings.size()==(digital?10u:2u));
        const auto& m=visual.meshes;
        const auto& paint=visual.acMaterials.at(m[0].material);
        const auto& glass=visual.acMaterials.at(m[1].material);
        const auto& badge=visual.acMaterials.at(m[4].material);
        const auto& decal=visual.acMaterials.at(m[5].material);
        CHECK(m[0].material==m[2].material && m[0].material==m[3].material);
        CHECK(m[0].material!=m[4].material && m[5].material!=m[4].material);
        CHECK(paint.diffuse==badge.diffuse && paint.diffuse==decal.diffuse);
        CHECK(!paint.blended && !paint.alphaTested && badge.alphaTested && !badge.blended);
        CHECK(glass.blended && !glass.alphaTested && decal.alphaTested && decal.blended);
        CHECK(IsExternalGlassMesh(m[1]) && !IsExternalGlassMesh(m[4]) && IsExternalGlassMesh(m[5]));
        CHECK(paint.params.specular==.75f && badge.params.specular==.125f);
        CHECK(paint.params.useDetail && paint.params.detailTiling==7.f && glass.params.alphaRef==.25f);
        CHECK(paint.params.emission[0]==.4f && paint.params.emission[1]==.5f &&
              paint.params.emission[2]==.6f);
        CHECK(visual.textures.at(paint.diffuse).dds.at(128)==0x55);
        CHECK(visual.textures.at(paint.normal).dds.at(128)==0x22);
        CHECK(visual.textures.at(paint.maps).dds.at(128)==0x33);
        CHECK(visual.textures.at(paint.detail).dds.at(128)==0x44);
        CHECK(badge.normal==~0u && badge.maps==~0u && badge.detail==~0u);
        const auto& window=visual.textures.at(glass.diffuse);
        CHECK(window.format==TextureFormat::ARGB32 && window.width==2 && window.height==2);
        Texture roundtrip;
        CHECK(ParseDds(window.dds.data(),window.dds.size(),roundtrip,false));
        CHECK(U32(window.dds.data()+128)==0x06121212u && U32(window.dds.data()+132)==0xffa5a5a5u);
        CHECK(U32(window.dds.data()+136)==0x34484848u && U32(window.dds.data()+140)==0x56efefefu);
        if(digital){
            const auto inkId=m.at(6).material;
            for(unsigned i=6;i<14;++i)CHECK(m[i].material==inkId);
            const auto& ink=visual.acMaterials.at(inkId);
            CHECK(inkId!=ink.diffuse && U32(visual.textures.at(ink.diffuse).dds.data()+128)==0xffff8018u);
            CHECK(!ink.blended && !ink.alphaTested && ink.normal==~0u && ink.maps==~0u && ink.detail==~0u);
        }
        Model stock;
        CHECK(ParseExternalKn5(v.b.data(),v.b.size(),stock,why,live));
        CHECK(!stock.acVisual && stock.acMaterials.empty() && !stock.pbrEnabled);
        CHECK(stock.textures.size()==(digital?3u:2u));
    }
    VisualFixture v;
    Model visual;
    const Kn5DataFiles live{{"analog_instruments.ini",v.analog}};
    auto parse=[&](const VisualFixture& f,const Kn5TextureOverride& lookup={}){
        return ParseExternalKn5Visual(f.b.data(),f.b.size(),visual,why,live,lookup);
    };
    Bytes base(v.b.begin()+static_cast<std::ptrdiff_t>(v.dds),
               v.b.begin()+static_cast<std::ptrdiff_t>(v.dds+136));
    auto replace=[&](const char* select,const Bytes& bytes){
        return [select,&bytes](std::string_view ref,Bytes& result,std::string&){
            if(ref!=select)return R::Missing;
            result=bytes;return R::Found;
        };
    };
    // Only the Badge is outside the cabin and not a gauge or transparent.
    // Its 4x4 BC1 paint has alpha 1. A cut at 1 must not certify an exterior,
    // even though all its triangles, the glass and the instruments upload.
    const auto top=(std::numeric_limits<float>::max)();
    for(auto version:{5u,6u})for(float ref:{1.f,255.f,top,std::nextafter(1.f,0.f),
            0.f,-0.f,-1.f,-top,std::numeric_limits<float>::quiet_NaN(),
            std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity()}){
        for(VisualFixture::Coverage c: {VisualFixture::Coverage{2,false,ref},
                {0,true,ref},{0,false,ref},{1,false,ref}}){
            VisualFixture cut(version,"Base_N.dds","txIgnore",true,&c);
            if(!std::isfinite(ref)){
                CHECK(!parse(cut)&&why=="KN5_NONFINITE");continue;
            }
            const bool tested=c.tested||c.blend==2;
            if(c.blend==1||(tested&&ref>=1.f)){
                CHECK(!parse(cut)&&why=="KN5_NO_EXTERIOR_BODY");
                // Never discard an otherwise valid body with a hidden decal.
                set(cut.b,cut.root+12,7);triangle(cut.b,"VisibleBody",0);
                CHECK(parse(cut)&&visual.meshes.size()==7);
            }else CHECK(parse(cut));
            const auto& badge=visual.acMaterials.at(visual.meshes.at(4).material);
            float regs[24]{},eye[3]{};
            CHECK(AcMaterial::PixelConstants(badge.params,eye,0,badge.blended,badge.alphaTested,regs));
            CHECK((regs[7]==1.f)==((c.blend==1||tested)&&ref>=1.f));
            if(ref==std::nextafter(1.f,0.f)&&tested)CHECK(regs[7]==ref);
            Model legacy;
            CHECK(ParseExternalKn5(cut.b.data(),cut.b.size(),legacy,why,live)&&!legacy.acVisual);
        }
    }
    // An HR with only a fully clipped badge must not mask its LR sibling
    // or that sibling's gauges. A single live HR panel still takes priority.
    for(auto version:{5u,6u})for(bool hrFirst:{false,true})for(bool panel:{false,true})
    for(float ref:{1.f,255.f,top,std::nextafter(1.f,0.f)}){
        for(VisualFixture::Coverage c:{VisualFixture::Coverage{2,false,ref},{0,true,ref},{0,false,ref}}){
            const bool useLow=!panel && (c.tested||c.blend==2) && ref>=1.f;
            VisualFixture car(version,"Base_N.dds","txIgnore",true,&c);
            auto& b=car.b;b.resize(car.root);
            transform(b,"ROOT",useLow?4:6);
            auto gauges=[&]{
                transform(b,"ARROW_SPEED",1);triangle(b,"Speed",0);
                transform(b,"ARROW_RPM",1);triangle(b,"RPM",0);
            };
            Offsets badge{};
            auto high=[&]{
                transform(b,"COCKPIT_HR",panel?2:1);badge=triangle(b,"Badge",2);
                if(panel)triangle(b,"Solid",0);
            };
            auto low=[&]{
                transform(b,"COCKPIT_LR",useLow?3:1);triangle(b,"Dashboard",0);
                if(useLow)gauges();
            };
            if(hrFirst){high();low();}else{low();high();}
            triangle(b,"Body",0);triangle(b,"Windscreen",1);
            if(!useLow)gauges();
            CHECK(parse(car)&&visual.meshes.size()==5u+unsigned(useLow)+unsigned(panel));
            CHECK(visual.dashboardBindings.size()==2u);
            // Selection does not bypass validation of a discarded cutout.
            if(useLow){b[badge.indices]=9;CHECK(!parse(car)&&why=="KN5_INDEX");}
        }
    }
    // A selected skin can supply an absent embedded key. Only the exact name
    // may override; missing uses embedded data; a rejected/malformed override is final.
    auto skin=base;skin[128]=0xb7;
    // A valid skin basename may contain '+' (or other printable punctuation).
    // Do not use the much narrower analog LUT allowlist to silently skip a match.
    CHECK(parse(VisualFixture(6,"Racer+01.png"),replace("racer+01.png",skin)));
    unsigned escaped=0;
    auto confined=[&](std::string_view path,Bytes&,std::string&){
        if(path.find('/')!=path.npos)++escaped;
        return R::Missing;
    };
    CHECK(!parse(VisualFixture(6,"../Escape.png"),confined) && escaped==0);
    CHECK(!parse(VisualFixture(6,"no\nentry.dds")) && why.find('\n')==why.npos);
    VisualFixture named(5,"Replace.png");
    CHECK(parse(named,replace("replace.png",skin)));
    CHECK(visual.textures.at(visual.acMaterials.at(0).normal).dds[128]==0xb7);
    const auto previous=visual.vertices;
    auto unchanged=[&](){return visual.acVisual && visual.vertices==previous &&
            visual.textures.at(visual.acMaterials.at(0).normal).dds[128]==0xb7;};
    CHECK(!parse(named) && why.find("KN5_VISUAL_MISSING_TEXTURE")==0 && unchanged());
    auto rejected=[](std::string_view ref,Bytes&,std::string& error){
        if(ref!="packed.dds")return R::Missing;
        error="SKIN_TEST_DENIED";return R::Rejected;
    };
    CHECK(!parse(v,rejected) && why=="SKIN_TEST_DENIED" && unchanged());
    auto bad=skin;set(bad,84,0x30315844u);
    for(const auto* name:{"car.dds","base_n.dds","packed.dds","fine.dds","inside.dds"}){
        CHECK(!parse(v,replace(name,bad)) && why.find("KN5_VISUAL_UNSUPPORTED_DDS")==0 && unchanged());
    }
    CHECK(!parse(VisualFixture(5,"missing.dds")) && unchanged());
    CHECK(!parse(VisualFixture(5,"Base_N.dds","txNormal")) && why=="KN5_VISUAL_SLOT_ID" && unchanged());
    CHECK(!parse(VisualFixture(6,"Base_N.dds","txDiffuse")) && why=="KN5_DIFFUSE_ID" && unchanged());
    CHECK(parse(VisualFixture(5,"Base_N.dds","txDetail",false)));
    CHECK(visual.acMaterials[0].detail==~0u && visual.textures.size()==4);
    CHECK(parse(VisualFixture(6,"CAR.DDS")));
    CHECK(visual.acMaterials[0].normal==visual.acMaterials[0].diffuse && visual.textures.size()==4);

    // The A8L8 role restriction must survive caching. Every authored mip is expanded.
    auto la=base;set(la,8,0x2100fu);set(la,12,2);set(la,16,2);set(la,20,4);
    set(la,80,0x20001u);set(la,84,0);set(la,88,16);set(la,92,0xff);set(la,104,0xff00);
    CHECK(!parse(v,replace("base_n.dds",la)) && why=="KN5_VISUAL_A8L8_WINDOW_ONLY");
    set(la,108,0x401008u);set(la,28,2);la.push_back(0x38);la.push_back(0x22);
    CHECK(parse(v,replace("inside.dds",la)));
    const auto& levels=visual.textures.at(visual.acMaterials.at(1).diffuse);
    CHECK(levels.mips==2 && levels.dds.size()==148 && U32(levels.dds.data()+144)==0x22383838);
    la.pop_back();
    CHECK(!parse(v,replace("inside.dds",la)) && why.find("KN5_VISUAL_UNSUPPORTED_DDS")==0);
    auto alpha=[&](const Bytes& d,bool visible){
        const bool ok=parse(v,replace("inside.dds",d));
        return visible?ok:(!ok && why=="KN5_VISUAL_WINDOW_FULLY_OPAQUE");
    };
    auto bc=base;std::fill(bc.begin()+128,bc.end(),0);
    CHECK(alpha(bc,false));
    bc[135]=192;CHECK(alpha(bc,true)); // actual DXT1 transparent selector at bottom right
    bc[128]=1;CHECK(alpha(bc,false));  // this palette is fully opaque
    bc=base;bc.resize(144);set(bc,20,16);set(bc,84,0x33545844u);
    std::fill_n(bc.begin()+128,8,255);CHECK(alpha(bc,false));
    bc[135]=0xef;CHECK(alpha(bc,true));
    set(bc,84,0x35545844u);std::fill_n(bc.begin()+128,8,0);bc[128]=255;
    CHECK(alpha(bc,false));bc[135]=32;CHECK(alpha(bc,true)); // selector 1 at final texel
    bc[128]=0;bc[129]=255;std::fill_n(bc.begin()+130,6,255);CHECK(alpha(bc,false));
    bc[135]=0xdf;CHECK(alpha(bc,true)); // selector 6 => zero, not 255
    // Top-left 1x1 is opaque. Transparent padding elsewhere must not qualify the window.
    set(bc,12,1);set(bc,16,1);CHECK(alpha(bc,false));
    bc[130]=0xfe;CHECK(alpha(bc,true));
    // Missing source diffuse is the sole swatch exception; a missing named map isn't.
    GaugeFixture grey;
    constexpr std::string_view multi="ksPerPixelMultiMap";
    auto it=std::search(grey.b.begin(),grey.b.end(),multi.begin(),multi.end());
    CHECK(it!=grey.b.end());
    *it='x'; // no longer a MultiMap shader: unrelated txMaps is not a production material
    CHECK(!ParseExternalKn5Visual(grey.b.data(),grey.b.size(),visual,why,live)&&why=="KN5_NO_EXTERIOR_BODY");
    // Keep the missing-diffuse swatch test on a car with an actual exterior.
    set(grey.b,grey.root+12,5);
    triangle(grey.b,"ExteriorPanel",0);
    CHECK(ParseExternalKn5Visual(grey.b.data(),grey.b.size(),visual,why,live));
    CHECK(visual.textures.at(visual.acMaterials.at(1).diffuse).dds.at(131)==10);
    return 0;
}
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

    // Read through the managed streamed parser twice. An authoring tool can
    // leave a tangent undefined on a degenerate UV island. Our 32-byte GPU
    // vertex does not contain a tangent; compare every output vertex/index.
    {
        VisualFixture src;
        set(src.b,src.root+12,7);
        const auto off=triangle(src.b,"NoPrivateMeshNameInLog",0);
        const Kn5DataFiles files{{"analog_instruments.ini",src.analog}};
        Kn5TextureOverride visual{};
        auto parse=[&](Model& out) {
            Kn5Detail::Input input{src.b.size(),&src.b,
                [](void* ctx,std::uint64_t pos,std::uint8_t* out,std::size_t n) {
                    const auto& bytes=*static_cast<const Bytes*>(ctx);
                    if(pos>bytes.size() || n>bytes.size()-pos)return false;
                    std::memcpy(out,bytes.data()+static_cast<std::size_t>(pos),n);
                    return true;
                }};
            return ParseExternalKn5Stream(input,out,why,files,&visual);
        };
        Model clean,actual;
        CHECK(parse(clean));
        const auto at=off.vertices+44u; // second indexed vertex, not byte zero
        set(src.b,at+32,0x7fc00001u); // tangent.x: NaN
        set(src.b,at+36,0x7f800000u); // tangent.y: infinity
        set(src.b,at+40,0x7f7fffffu); // tangent.z: large finite
        CHECK(parse(actual));
        CHECK(actual.meshes.size()==clean.meshes.size() && actual.vertices==clean.vertices);
        for(std::size_t i=0;i<clean.meshes.size();++i){
            const auto& a=actual.meshes[i];const auto& b=clean.meshes[i];
            CHECK(a.indices==b.indices && a.vertices.size()==b.vertices.size());
            CHECK(!std::memcmp(a.vertices.data(),b.vertices.data(),b.vertices.size()*sizeof(Vertex)));
        }
        const std::array<const char*,8> fields{{"PX","PY","PZ","NX","NY","NZ","U","V"}};
        for(unsigned k=0;k<fields.size();++k)for(unsigned bad:{0x7fc00001u,0x472fc800u}){
            const auto fieldAt=at+k*4u;
            const auto previous=U32(src.b.data()+fieldAt);
            set(src.b,fieldAt,bad);
            CHECK(!parse(actual) && actual.meshes.size()==clean.meshes.size());
            CHECK(why.find(std::string("KN5_VERTEX_RANGE_")+fields[k]+
                  (bad==0x7fc00001u?"_NF_N":"_MAG_N"))==0);
            CHECK(why.find("_V1of3_O"+std::to_string(fieldAt)+"_B"+std::to_string(bad)+"_S44")!=why.npos);
            CHECK(why.size()<=96 && why.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_")==why.npos);
            set(src.b,fieldAt,previous);
        }
    }
    // Large constant UV in an isolated triangle is lossless when all
    // ordinary maps wrap and no scaled detail texture is sampled.
    {
        VisualFixture f;
        set(f.b,f.root+12,7);
        const auto tri=triangle(f.b,"ConstantWrapped",2); // diffuse-only badge
        const Kn5DataFiles files{{"analog_instruments.ini",f.analog}};
        Model clean,adjusted;
        CHECK(ParseExternalKn5Visual(f.b.data(),f.b.size(),clean,why,files));
        for(unsigned i=0;i<3;++i) set(f.b,tri.vertices+i*44u+28,0x47434DC5u);
        CHECK(ParseExternalKn5Visual(f.b.data(),f.b.size(),adjusted,why,files));
        CHECK(adjusted.meshes.size()==clean.meshes.size());
        const auto& actual=adjusted.meshes.back();
        const auto& expected=clean.meshes.back();
        CHECK(actual.indices==expected.indices);
        CHECK(actual.vertices.size()==3);
        for(unsigned i=0;i<3;++i) {
            auto v=actual.vertices[i];CHECK(v.v==.76953125f);
            v.v=expected.vertices[i].v;
            CHECK(!std::memcmp(&v,&expected.vertices[i],sizeof(Vertex)));
        }
        set(f.b,tri.vertices+28,0x47434DC4u); // varying UV is not a constant seam
        CHECK(!ParseExternalKn5Visual(f.b.data(),f.b.size(),adjusted,why,files));
        CHECK(why.find("KN5_VERTEX_RANGE_V_MAG")==0);
        for(unsigned i=0;i<3;++i) set(f.b,tri.vertices+i*44u+28,0x47800001u); // above hard cap
        CHECK(!ParseExternalKn5Visual(f.b.data(),f.b.size(),adjusted,why,files));
        CHECK(why.find("KN5_VERTEX_RANGE_V_MAG")==0);
        for(unsigned i=0;i<3;++i) set(f.b,tri.vertices+i*44u+28,0xc7434dc5u);
        CHECK(ParseExternalKn5Visual(f.b.data(),f.b.size(),adjusted,why,files));
        for(const auto& v:adjusted.meshes.back().vertices) CHECK(v.v==.23046875f);
    }
    // Name alone cannot waive real windscreen alpha requirements. Only
    // corroborated opaque authored sparse trim is eligible and wide
    // opaque panes or transparent versions never receive this exception.
    {
        Kn5Detail::Material mat;mat.blackWindscreenTrim=true;mat.diffuse="black.dds";
        Mesh strip;
        strip.vertices={{0,0,0,0,1,0,0,0},{1,0,1,0,1,0,0,1},{.48f,0,.52f,0,1,0,1,0}};
        strip.indices={0,1,2};
        IndexedMeshBounds bounds;
        CHECK(ComputeIndexedMeshBounds(strip,bounds));
        CHECK(Kn5Detail::OpaqueWindscreenTrim(mat,"windscreen_int_black_gls",false,strip,bounds));
        CHECK(Kn5Detail::OpaqueWindscreenTrim(mat,"windscreen_ext_black_gls",false,strip,bounds));
        CHECK(!Kn5Detail::OpaqueWindscreenTrim(mat,"windscreen",false,strip,bounds));
        CHECK(!Kn5Detail::OpaqueWindscreenTrim(mat,"windscreen_int_black_gls",true,strip,bounds));
        mat.alpha=true;CHECK(!Kn5Detail::OpaqueWindscreenTrim(mat,"windscreen_int_black_gls",false,strip,bounds));
        mat.alpha=false;mat.diffuse="glass.dds";
        CHECK(!Kn5Detail::OpaqueWindscreenTrim(mat,"windscreen_int_black_gls",false,strip,bounds));
        mat.diffuse="black.dds";mat.blackWindscreenTrim=false;
        CHECK(!Kn5Detail::OpaqueWindscreenTrim(mat,"windscreen_int_black_gls",false,strip,bounds));
        mat.blackWindscreenTrim=true;
        strip.vertices[2].x=0;strip.vertices[2].z=1; // fully opaque half-screen
        CHECK(ComputeIndexedMeshBounds(strip,bounds));
        CHECK(!Kn5Detail::OpaqueWindscreenTrim(mat,"windscreen_int_black_gls",false,strip,bounds));
    }
    // Real AC digital SPEED can remain useful when the authored analog
    // curve is unrepresentable. Digit glyphs are independent of needle
    // and gear masks, and optional LCD input never suppresses a valid body.
    {
        VisualFixture f;
        Kn5DataFiles files{{"analog_instruments.ini","[SPEED_INDICATOR]\nSTEP=230\nOBJECT_NAME=ARROW_SPEED\n[RPM_INDICATOR]\nSTEP=.0228\nOBJECT_NAME=ARROW_RPM\n"},
                           {"digital_instruments.ini","[ITEM_0]\nTYPE=SPEED\nPARENT=DISPLAY_DATA\nPOSITION=-.042,0,0\nSIZE=.04\nCOLOR=210,255,30,255\nALIGN=RIGHT\nUNITS=KMH\n"}};
        Kn5TextureOverride visual;
        auto parse=[&](Model& out,Kn5Gauges::ManagerDials& dials){
            Kn5Detail::Input input{f.b.size(),&f.b,[](void* ctx,std::uint64_t pos,std::uint8_t* out,std::size_t n){
                const auto& bytes=*static_cast<const Bytes*>(ctx);
                if(pos>bytes.size() || n>bytes.size()-pos)return false;
                std::memcpy(out,bytes.data()+static_cast<std::size_t>(pos),n);
                return true;
            }};
            return ParseExternalKn5Stream(input,out,why,files,&visual,nullptr,&dials);
        };
        Model result;Kn5Gauges::ManagerDials dials{};
        CHECK(parse(result,dials));
        CHECK(dials.staticMask==1u && DashboardNeedleMask(result.dashboardBindings.data(),result.dashboardBindings.size())==2u);
        CHECK(DashboardGearMask(result.dashboardBindings.data(),result.dashboardBindings.size())==0u);
        const auto digits=[](const Model& m,const DashboardTelemetry& telemetry) {
            std::vector<unsigned> out;
            for(const auto& b:m.dashboardBindings)if(b.kind==DashboardKind::SpeedDigitVisible && DashboardMeshVisible(&b,telemetry))out.push_back(b.gear);
            return out;
        };
        CHECK(digits(result,SanitizeDashboardTelemetry(0.f,1000u,0u))==std::vector<unsigned>{0});
        CHECK(digits(result,SanitizeDashboardTelemetry(9.f,1000u,3u))==std::vector<unsigned>{9});
        CHECK(digits(result,SanitizeDashboardTelemetry(10.f,1000u,3u))==(std::vector<unsigned>{0,11}));
        CHECK(digits(result,SanitizeDashboardTelemetry(120.f,1000u,3u))==(std::vector<unsigned>{0,12,21}));
        CHECK(digits(result,SanitizeDashboardTelemetry(500.f,1000u,3u))==(std::vector<unsigned>{0,10,25}));
        CHECK(digits(result,DashboardTelemetry{}).empty());
        unsigned digitBindings=0;
        for(const auto& b:result.dashboardBindings)if(b.kind==DashboardKind::SpeedDigitVisible){
            ++digitBindings;
            CHECK(ValidDashboardBinding(b,static_cast<unsigned>(result.meshes.size())));
            CHECK(IsDashboardReadout(&b) && DashboardAngle(b,SanitizeDashboardTelemetry(120.f,1000u,3u))==0.f);
        }
        CHECK(digitBindings==30u);
        files["digital_instruments.ini"]="[ITEM_0]\nTYPE=SPEED\nPARENT=MISSING_LCD\nSIZE=.04\nALIGN=RIGHT\nUNITS=KMH\n";
        CHECK(parse(result,dials));
        CHECK(digits(result,SanitizeDashboardTelemetry(120.f,1000u,3u)).empty());
        files["digital_instruments.ini"]="[ITEM_0]\nTYPE=SPEED\nPARENT=DISPLAY_DATA\nSIZE=invalid\nALIGN=RIGHT\nUNITS=KMH\n";
        CHECK(parse(result,dials));
        CHECK(digits(result,SanitizeDashboardTelemetry(120.f,1000u,3u)).empty());
    }
    CHECK(mirrorChecks(why)==0);
    CHECK(shiftPartChecks(why)==0);
    CHECK(visualChecks(why)==0);
    CHECK(visualRgbChecks(why)==0);
    CHECK(subBlockChecks(why)==0);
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
    // Never describe a short buffer as a giant allocation. The aggregate
    // KN5 size is not an OVC sidecar bound; real over-limit files and
    // >32-bit seek offsets are covered by external_car_kn5_worker_test.py.
    auto trailing=f.b;trailing.push_back(0);
    CHECK(rejected(trailing.data(),trailing.size()) && why=="KN5_TRAILING_DATA");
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
    // A broken pane can itself be active and use a normal glass material.
    // Match the full AC damage prefix, including its unsuffixed parent, not
    // just _FRONT_ etc.; still parse and check the hidden subtree's data.
    for(auto version:{5u,6u})for(const char* damage:{"DAMAGE_GLASS","Damage_Glass0","DAMAGE_GLASS_FRONT_1"}) {
        Fixture a(version);
        set(a.b,a.root+12,4);
        transform(a.b,damage,1);
        transform(a.b,"PaneGroup",1);
        const auto broken=triangle(a.b,"FrontCracked",1);
        Model intact;
        CHECK(ParseExternalKn5(a.b.data(),a.b.size(),intact,why));
        CHECK(intact.meshes.size()==2 && intact.vertices==6 && intact.triangles==2);
        a.b[a.glass.visible]=0;
        CHECK(bad(a.b) && why=="KN5_NO_WINDOW");
        set(a.b,broken.indices,3);
        CHECK(bad(a.b) && why=="KN5_INDEX");
    }
    for(auto version:{5u,6u}) {
        Fixture a(version);
        useDxt3(a);
        const auto d=a.dds;
        const auto source=a.b;
        Model parsed;
        CHECK(ParseExternalKn5(a.b.data(),a.b.size(),parsed,why));
        const auto& paint=parsed.textures.at(parsed.meshes[0].material);
        CHECK(paint.format==TextureFormat::DXT3);
        CHECK(paint.width==8 && paint.height==8 && paint.mips==4 && paint.dds.size()==240);
        CHECK(a.b==source && std::equal(paint.dds.begin(),paint.dds.end(),source.begin()+d));
        Texture ovc;
        CHECK(!ParseDds(paint.dds.data(),paint.dds.size(),ovc,false)); // OVC still rejects BC2
        CHECK(!ParseDds(paint.dds.data(),paint.dds.size(),ovc,true));
        for(auto field:{80u,108u,20u,28u}) {
            a.b=source;set(a.b,d+field,0);
            CHECK(bad(a.b) && why=="KN5_UNSUPPORTED_DDS");
        }
        a.b=source;set(a.b,d+112,0x200);
        CHECK(bad(a.b) && why=="KN5_UNSUPPORTED_DDS");
        a.b=source;set(a.b,d+84,0x32545844u); // premultiplied DXT2 is different
        CHECK(bad(a.b) && why=="KN5_UNSUPPORTED_DDS");
        a.b=source;set(a.b,d-4,239);
        a.b.erase(a.b.begin()+static_cast<std::ptrdiff_t>(d+239));
        CHECK(bad(a.b) && why=="KN5_UNSUPPORTED_DDS");
        a.b=source;set(a.b,d+8,0x81007u);set(a.b,d+28,0);set(a.b,d+108,0x1000u);
        set(a.b,d-4,192);
        a.b.erase(a.b.begin()+static_cast<std::ptrdiff_t>(d+192),
                  a.b.begin()+static_cast<std::ptrdiff_t>(d+240));
        CHECK(ParseExternalKn5(a.b.data(),a.b.size(),parsed,why));
        CHECK(parsed.textures.at(parsed.meshes[0].material).mips==1 && !a.b[d+28]);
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
    // A genuine pair of named transform subtrees; no body-name guessing.
    for(unsigned version:{5u,6u}) {
        const GaugeFixture g(version);
        const Kn5DataFiles files{{"analog_instruments.ini",g.analog}};
        CHECK(ParseExternalKn5(g.b.data(),g.b.size(),extra,why,files));
        CHECK(extra.dashboardEnabled && !extra.pbrEnabled);
        CHECK(extra.dashboardBindings.size()==2 && extra.meshes.size()==4);
        CHECK(BatchExternalOpaqueMeshes(extra)==0);
        auto speed=extra.dashboardBindings[0],rpm=extra.dashboardBindings[1];
        CHECK(speed.kind==DashboardKind::SpeedNeedle && speed.meshIndex==2);
        CHECK(rpm.kind==DashboardKind::RpmNeedle && rpm.meshIndex==3);
        CHECK(speed.pivot[0]==-0.5f && speed.pivot[1]==0.5f && speed.pivot[2]==-1.875f);
        CHECK(speed.axis[2]==-1.f && rpm.axis[2]==-0.8f && rpm.axis[1]==0.6f);
        CHECK(ValidDashboardBinding(speed,4) && ValidDashboardBinding(rpm,4));
        const auto t=SanitizeDashboardTelemetry(112.5f,3100,2u);
        CHECK(std::abs(DashboardAngle(speed,t)-1.5707963f)<1e-5f);
        CHECK(std::abs(DashboardAngle(rpm,t)-1.5707963f)<1e-5f);
        const auto r=DashboardLocalRotation(speed,t);
        CHECK(std::abs(r[1]+1.f)<1e-5f && std::abs(r[4]-1.f)<1e-5f);
        CHECK(std::abs(r[12]+1.f)<1e-5f && std::abs(r[13])<1e-5f);
    }
    const GaugeFixture g(6,true);
    const auto read=[&](const GaugeFixture& candidate,const Kn5DataFiles& files) {
        return ParseExternalKn5(candidate.b.data(),candidate.b.size(),extra,why,files);
    };
    Kn5DataFiles files{{"analog_instruments.ini",g.analog},{"digital_instruments.ini",g.digital}};
    CHECK(read(g,files));
    CHECK(extra.meshes.size()==13 && extra.dashboardBindings.size()==11);
    CHECK(extra.textures.size()==3);
    CHECK(DashboardGearMask(extra.dashboardBindings.data(),extra.dashboardBindings.size())==0xffu);
    CHECK(BatchExternalOpaqueMeshes(extra)==0);
    CHECK(extra.dashboardBindings[0].pivot==extra.dashboardBindings[1].pivot);
    CHECK(extra.dashboardBindings[1].kind==DashboardKind::SpeedNeedle);
    CHECK(extra.dashboardBindings[2].kind==DashboardKind::RpmNeedle);
    const auto& firstGlyph=extra.meshes.at(extra.dashboardBindings[3].meshIndex);
    const auto& ink=extra.textures.at(firstGlyph.material).dds;
    CHECK(ink.at(128)==24 && ink.at(129)==128 && ink.at(130)==255);
    CHECK(std::abs(firstGlyph.vertices[0].x+0.2572f)<1e-5f);
    CHECK(std::abs(firstGlyph.vertices[0].y-0.5396f)<1e-5f);
    CHECK(std::abs(firstGlyph.vertices[0].z+1.7497f)<1e-5f);
    for(unsigned gear=0;gear<=7;++gear) {
        unsigned visible=0;
        for(const auto& binding:extra.dashboardBindings) {
            CHECK(ValidDashboardBinding(binding,13));
            if(binding.kind!=DashboardKind::GearVisible)continue;
            const auto sample=SanitizeDashboardTelemetry(62.f,4200u,gear);
            if(DashboardMeshVisible(&binding,sample)) {
                CHECK(binding.gear==gear);
                ++visible;
            }
        }
        CHECK(visible==1);
    }

    std::string leaf;
    CHECK(Kn5LodZeroName("\xef\xbb\xbf[LOD_1]\nFILE=b.kn5\r\n[lod_0]\nfile = Main-A.KN5 ; test",leaf,why));
    CHECK(leaf=="Main-A.KN5");
    for(const auto* file:{"../bad.kn5","C:/x.kn5","NUL.kn5","COM2.kn5","collider.kn5","T.kn5:ADS","file.txt"}) {
        CHECK(!Kn5LodZeroName(std::string("[LOD_0]\nFILE=")+file,leaf,why));
        CHECK(leaf.empty());
    }
    CHECK(!Kn5LodZeroName("[LOD_1]\nFILE=b.kn5",leaf,why));
    CHECK(!Kn5LodZeroName("[LOD_0]\nFILE=a.kn5\nFILE=b.kn5",leaf,why));
    std::vector<std::string> refs;
    const std::string curves="[SPEED_INDICATOR]\nOBJECT_NAME=\nLUT=(0=10|50=90|100=110)\n"
        "[rpm_indicator]\nLUT=RPM-Cal.LUT // external\n";
    CHECK(Kn5GaugeLutNames(curves,refs,why) && refs.size()==1 && refs[0]=="RPM-Cal.LUT");
    CHECK(!Kn5GaugeLutNames("[RPM_INDICATOR]\nLUT=../evil.lut",refs,why) && refs.empty());
    files={{"analog_instruments.ini",curves},{"rpm-cal.lut","0|-5\n3000|60 ;low\n6000|240\n"}};
    CHECK(read(g,files));
    const auto& sb=extra.dashboardBindings[0];
    const auto& rb=extra.dashboardBindings[2];
    const float rad=0.01745329252f;
    CHECK(std::abs(DashboardAngle(sb,SanitizeDashboardTelemetry(75,0,0))-100*rad)<1e-5f);
    CHECK(std::abs(DashboardAngle(sb,SanitizeDashboardTelemetry(125,0,0))-110*rad)<1e-5f);
    CHECK(std::abs(DashboardAngle(rb,SanitizeDashboardTelemetry(0,4500,0))-150*rad)<1e-5f);
    CHECK(std::abs(DashboardAngle(rb,SanitizeDashboardTelemetry(0,7000,0))-240*rad)<1e-5f);
    files={{"analog_instruments.ini",g.analog+"MIN_VALUE=500\n"}};
    CHECK(read(g,files));
    CHECK(std::abs(DashboardAngle(extra.dashboardBindings[2],SanitizeDashboardTelemetry(0,100,0))+3*rad)<1e-5f);
    CHECK(std::abs(DashboardAngle(extra.dashboardBindings[2],SanitizeDashboardTelemetry(0,3600,0))-90*rad)<1e-5f);
    const auto rejectLive=[&](const GaugeFixture& a,const Kn5DataFiles& data) {
        why.clear();
        return !read(a,data) && !why.empty() && extra.dashboardBindings.size()==3 &&
            extra.meshes.size()==5;
    };
    CHECK(rejectLive(g,{}));
    CHECK(rejectLive(g,{{"analog_instruments.ini",curves}}));
    for(const auto* lut:{"0|1","0|5\n0|6","0|42\n10|42","0|5\n1|nan","0|1\n1|1900","2=1\n3=2"}) {
        CHECK(rejectLive(g,{{"analog_instruments.ini",curves},{"rpm-cal.lut",lut}}));
    }
    for(const auto* badItem:{"[ITEM_1]\nTYPE=GEAR\nPARENT=NOT_HERE",
                             "[ITEM_0]\nTYPE=GEAR\nPARENT=DISPLAY_DATA\nSIZE=1",
                             "[ITEM_0]\nTYPE=GEAR\nPARENT=DISPLAY_DATA\nPOSITION=0,-1,0",
                             "[ITEM_0]\nTYPE=GEAR\nPARENT=DISPLAY_DATA\nCOLOR=255,256,0"}) {
        CHECK(rejectLive(g,{{"analog_instruments.ini",g.analog},{"digital_instruments.ini",badItem}}));
    }
    for(const auto* tail:{"STEP=nan","STEP=1.5oops","STEP=0","LUT=(1=0|0=1)","LUT=()",
                          "OBJECT_NAME=ARROW_SPEED\nSTEP=1","OBJECT_NAME=Panels\nSTEP=1",
                          "OBJECT_NAME=absent\nSTEP=1","STEP=+-0.03","STEP=1\nSTEP=2"}) {
        const std::string a=std::string("[SPEED_INDICATOR]\nSTEP=0.7\n[RPM_INDICATOR]\n")+tail;
        CHECK(rejectLive(g,{{"analog_instruments.ini",a}}));
    }
    CHECK(rejectLive(g,{{"analog_instruments.ini",std::string(65537,' ')}}));
    CHECK(rejectLive(g,{{"analog_instruments.ini",g.analog+std::string(1,'\0')}}));
    GaugeFixture hidden;
    hidden.b[hidden.rpm.visible]=0;
    CHECK(rejectLive(hidden,files) && why=="KN5_GAUGE_RPM_MESH_MISSING");
    hidden=GaugeFixture();
    hidden.b[hidden.speed.renderable]=0;
    CHECK(rejectLive(hidden,files) && why=="KN5_GAUGE_SPEED_MESH_MISSING");
    std::cout<<"KN5 parser: "<<checks<<" checks, including "<<f.b.size()<<" truncations\n";
    return 0;
}
