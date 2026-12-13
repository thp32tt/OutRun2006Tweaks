// Reuse only the synthetic source layouts. No game files or GPU required.
#define main kn5_base_parser_suite
#include "external_car_kn5_test.cpp"
#undef main

namespace {
Bytes rgba4k(std::uint8_t mark,bool omittedMips) {
    auto b=Kn5GearDetail::SolidInk({{1,2,3}}).dds;
    set(b,12,4096);set(b,16,4096);set(b,20,4096u*4u);
    if(omittedMips){set(b,8,0x100fu);set(b,28,0);}
    b.resize(128u+4u*4096u*4096u,mark);
    return b;
}
int selectedTextures() {
    std::string why;
    VisualFixture f;
    Model result;
    Kn5DataFiles live{{"analog_instruments.ini",f.analog},{"digital_instruments.ini",f.digital}};
    auto replace=[](std::string_view key,Bytes& data,std::string&){
        if(key!="base_n.dds"&&key!="packed.dds")return Kn5OverrideResult::Missing;
        const bool normal=key=="base_n.dds";
        data=rgba4k(normal?0x3c:0xaf,normal);
        return Kn5OverrideResult::Found;
    };
    CHECK(ParseExternalKn5Visual(f.b.data(),f.b.size(),result,why,live,replace));
    const auto& paint=result.acMaterials.at(result.meshes.at(0).material);
    const auto& n=result.textures.at(paint.normal);
    const auto& m=result.textures.at(paint.maps);
    CHECK(n.dds.size()+m.dds.size()>128u*1024u*1024u);
    CHECK(n.width==4096u&&n.height==4096u&&n.mips==1u&&U32(n.dds.data()+28)==1u);
    CHECK(n.dds.back()==0x3c&&m.dds.back()==0xaf&&m.width==4096u&&m.mips==1u);
    CHECK(result.dashboardBindings.size()==10u&&result.meshes.size()==14u);
    Texture tmp;
    CHECK(!ParseDds(n.dds.data(),n.dds.size(),tmp,false)); // OVC still capped at 2K.
    CHECK(!ParseDds(n.dds.data(),n.dds.size()-1,tmp,false,DdsSource::Kn5));
    CHECK(!ParseDds(n.dds.data(),n.dds.size(),tmp,true,DdsSource::Kn5));
    return 0;
}
int manyMaterials() {
    std::string why;
    VisualFixture f;
    auto& b=f.b;
    auto cursor=f.textures+4u;
    for(unsigned i=0;i<U32(b.data()+f.textures);++i){
        cursor+=8u+U32(b.data()+cursor+4);
        cursor+=4u+U32(b.data()+cursor);
    }
    CHECK(U32(b.data()+cursor)==3u);
    constexpr unsigned extra=260;
    set(b,cursor,3+extra);
    Bytes mats;
    for(unsigned i=0;i<extra;++i){
        const auto img="proxy"+std::to_string(i)+".dds";
        material(mats,"panel","ksPerPixel",img.c_str());
    }
    b.insert(b.begin()+static_cast<std::ptrdiff_t>(f.root),mats.begin(),mats.end());
    const auto root=f.root+mats.size();
    set(b,root+12,6+extra+512);
    for(unsigned i=0;i<extra;++i)triangle(b,"BodyPanel",3+i);
    const auto tail=b.size();
    for(unsigned i=0;i<512;++i)triangle(b,"SecondaryPanel",3+extra-1);
    auto replace=[](std::string_view key,Bytes& data,std::string&){
        if(key.substr(0,5)!="proxy")return Kn5OverrideResult::Missing;
        data=Kn5GearDetail::SolidInk({{4,5,6}}).dds;
        return Kn5OverrideResult::Found;
    };
    Model result;
    Kn5DataFiles live{{"analog_instruments.ini",f.analog},{"digital_instruments.ini",f.digital}};
    auto parse=[&]{return ParseExternalKn5Visual(b.data(),b.size(),result,why,live,replace);};
    CHECK(parse());
    CHECK(result.textures.size()==6u+extra&&result.acMaterials.size()==5u+extra);
    CHECK(result.meshes.size()==14u+extra&&result.dashboardBindings.size()==10u);
    CHECK(result.meshes.at(5u+extra).indices.size()==513u*3u);
    CHECK(result.meshes.at(5u+extra).material>255u);
    CHECK(result.acMaterials.at(result.meshes.at(5u+extra).material).diffuse>255u);
    CHECK(result.dashboardBindings.at(0).meshIndex==2u&&result.dashboardBindings.at(2).meshIndex==6u+extra);
    // Alternating materials cannot be merged without changing submission order.
    b.resize(tail);
    for(unsigned i=0;i<512;++i)triangle(b,"SecondaryPanel",3+(i&1));
    CHECK(!parse()&&why.find("KN5_DRAW_GROUPS")==0);
    CHECK(result.meshes.size()==14u+extra&&result.dashboardBindings.size()==10u);
    return 0;
}
}
int main(){
    static_assert(Kn5WorkingBudget(0,100)==0&&Kn5WorkingBudget(100,0)==0);
    static_assert(Kn5WorkingBudget(300,1024)==100&&Kn5WorkingBudget(1024,300)==100);
    static_assert(Kn5WorkingBudget(~0ull,~0ull)==0xffffffffu/3u);
    static_assert(Kn5MaxPictureBytes==89478612u&&MaxGpuPayloadBytes==112u*1024u*1024u);
    const auto payload=selectedTextures(),counts=manyMaterials();
    if(payload||counts)return 1;
    std::cout<<"KN5 selected payload >128 MiB, 4K DDS + gear, 256+ materials and batched draw groups: "<<checks<<" checks\n";
    return 0;
}
