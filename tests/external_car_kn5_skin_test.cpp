// Synthetic pictures only. Run with vendored miniz.c (compiled as C).
#include "../src/vr/game/external_car_kn5_skin.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <cstdlib>
namespace S=OutRunVR::DinoSidecar::Kn5Skin;
namespace D=OutRunVR::DinoSidecar;
namespace fs=std::filesystem;
using V=std::vector<std::uint8_t>;
static unsigned checks=0;
#define REQUIRE(x) do {++checks; if(!(x)) throw std::runtime_error(std::string("line ")+std::to_string(__LINE__)+": "+#x);} while(0)
void put32(V& v,unsigned x) {for(int j=3;j>=0;--j)v.push_back(std::uint8_t(x>>(j*8)));}
void chunk(V& png,const char* name,const V& data) {
    put32(png,static_cast<unsigned>(data.size()));const auto start=png.size();
    png.insert(png.end(),name,name+4);png.insert(png.end(),data.begin(),data.end());
    put32(png,static_cast<unsigned>(mz_crc32(0,png.data()+start,4+data.size())));
}
V png(unsigned w,unsigned h,unsigned type,const V& raw,const V& pal={},const V& tr={},bool extra=false) {
    V bytes{137,80,78,71,13,10,26,10},hdr;put32(hdr,w);put32(hdr,h);
    hdr.insert(hdr.end(),{8,static_cast<std::uint8_t>(type),0,0,0});
    chunk(bytes,"IHDR",hdr);
    if(!pal.empty())chunk(bytes,"PLTE",pal);
    if(!tr.empty())chunk(bytes,"tRNS",tr);
    V z(mz_compressBound(static_cast<mz_ulong>(raw.size())));
    mz_ulong n=static_cast<mz_ulong>(z.size());
    if(mz_compress2(z.data(),&n,raw.data(),static_cast<mz_ulong>(raw.size()),6)!=MZ_OK)throw std::runtime_error("fixture compression");
    z.resize(n);if(extra)z.push_back(0);
    chunk(bytes,"IDAT",V(z.begin(),z.begin()+z.size()/2));
    chunk(bytes,"IDAT",V(z.begin()+z.size()/2,z.end()));
    chunk(bytes,"IEND",{});
    return bytes;
}
void file(const fs::path& p,const V& bytes) {
    std::ofstream f(p,std::ios::binary);f.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));if(!f)throw std::runtime_error("fixture write");
}
struct Fixture {
    fs::path root=fs::temp_directory_path()/("ac62_skin_test_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::path car=root/"Car";fs::path skin=car/"skins"/"Red. 01";
    Fixture(){fs::create_directories(skin);}
    ~Fixture(){std::error_code ec;fs::remove_all(root,ec);}
};
int main()try {
    Fixture f;S::Index index;std::string err;unsigned reads=0;
    auto read=[&](const fs::path& p,std::size_t cap,V& out){
        ++reads;if(fs::file_size(p)>cap)return false;
        std::ifstream in(p,std::ios::binary);out.assign(std::istreambuf_iterator<char>(in),{});return !in.bad();
    };
    auto test=[&](const std::string& key,V& out){return S::ReadOverride(index,key,read,out,err);};
    const V source=D::Kn5Detail::Swatch(false).dds;V out{11,12};
    file(f.skin/"Body.DDS",source);
    REQUIRE(S::Open(f.car,L"Red. 01",index,err));REQUIRE(reads==0);
    REQUIRE(test("bODy.ddS",out)==S::Result::Found);REQUIRE(out==source);REQUIRE(reads==1);
    REQUIRE(test("extra.dds",out)==S::Result::Missing);REQUIRE(out.empty());REQUIRE(reads==1);
    REQUIRE(test("body.png",out)==S::Result::Missing); // no implicit extension substitution
    for(const auto* name:{"../Body.DDS","dir/Body.DDS","dir\\Body.DDS",R"(C:\Body.DDS)","body.dds:x","NUL.dds"}){
       REQUIRE(test(name,out)!=S::Result::Found);REQUIRE(reads==1);
    }
    for(auto s:{L"../Red. 01",L".",L"CON.foo",L"com1.test",L"Test.",L" Test",L"foo&bar",L"red\\skin"}){
        REQUIRE(!S::Open(f.car,s,index,err));REQUIRE(!err.empty());
    }
    REQUIRE(!S::Open(f.car,L"missing",index,err));
    REQUIRE(S::Open(f.root/"missing",L"",index,err));REQUIRE(test("body.dds",out)==S::Result::Missing);
    const V colors=png(2,2,6,{0,10,20,30,40,50,60,70,80, 2,1,2,3,4,5,6,7,8});
    file(f.skin/"paint.PnG",colors);file(f.skin/"ext_config.ini",{1,2});
    REQUIRE(S::Open(f.car,L"rED. 01",index,err));
    REQUIRE(test("paint.png",out)==S::Result::Found);
    D::Texture texture; REQUIRE(D::ParseDds(out.data(),out.size(),texture,false,D::DdsSource::Kn5));
    REQUIRE(texture.width==2&&texture.height==2&&texture.mips==1);
    REQUIRE((V(out.begin()+128,out.end())==V{30,20,10,40,70,60,50,80,33,22,11,44,77,66,55,88}));
    auto decode=[&](const V& b){return S::DecodePng(b.data(),b.size(),out);};
    for(unsigned filter=0;filter<=4;++filter){
        // Input rows reconstruct [10,30],[40,90]; prediction varies only on row two.
        const unsigned last[5]={90,50,60,55,50};
        V p=png(2,2,0,{0,10,30,static_cast<std::uint8_t>(filter),static_cast<std::uint8_t>(filter==2||filter==4?30:filter==3?35:40),static_cast<std::uint8_t>(last[filter])});
        REQUIRE(decode(p));REQUIRE(out[128]==10&&out[132]==30&&out[136]==40&&out[140]==90);
    }
    REQUIRE(decode(png(1,1,3,{0,1},{1,2,3,4,5,6},{255,41})));
    REQUIRE((V(out.begin()+128,out.end())==V{6,5,4,41}));
    REQUIRE(decode(png(1,1,2,{0,1,2,3},{},{0,1,0,2,0,3})));REQUIRE(out[131]==0);
    REQUIRE(decode(png(1,1,4,{0,19,37})));REQUIRE((V(out.begin()+128,out.end())==V{19,19,19,37}));
    REQUIRE(decode(png(4096,1,6,V(1u+4096u*4u,0))));
    REQUIRE(out.size()==128u+4096u*4u&&D::ParseDds(out.data(),out.size(),texture,false,D::DdsSource::Kn5));
    REQUIRE(!decode(png(8192,1,6,V(1u+8192u*4u,0))));
    auto bad=colors;bad.back()^=1;
    for(auto b:{bad,png(4096,1,6,{0,1,2,3,4}),png(3,1,6,{0,0}),png(1,1,6,{5,1,2,3,4}),
        png(1,1,6,{0,1,2,3}),png(1,1,6,{0,1,2,3,4,5}),png(1,1,6,{0,1,2,3,4},{},{},true),
        png(1,1,3,{0,1},{1,2,3}),png(1,1,3,{0,0}),png(1,1,6,{0,1,2,3,4},{},{1})}){
        REQUIRE(!decode(b));REQUIRE(out.empty());
    }
    bad=colors;bad.push_back(0);REQUIRE(!decode(bad));
    for(std::size_t n=0;n<colors.size();++n){REQUIRE(!S::DecodePng(colors.data(),n,out));}
    file(f.skin/"paint.PnG",{137,80});REQUIRE(test("paint.png",out)==S::Result::Rejected);REQUIRE(out.empty());
    file(f.skin/"body2.dds",{0,1});REQUIRE(S::Open(f.car,L"Red. 01",index,err));REQUIRE(test("body2.dds",out)==S::Result::Rejected);
    fs::create_directory(f.skin/"folder.dds"); REQUIRE(S::Open(f.car,L"Red. 01",index,err));REQUIRE(test("folder.dds",out)!=S::Result::Found);
#ifndef _WIN32
    fs::create_symlink(f.skin/"Body.DDS",f.skin/"link.dds");fs::create_hard_link(f.skin/"Body.DDS",f.skin/"hard.dds");
    REQUIRE(S::Open(f.car,L"Red. 01",index,err));auto before=reads;
    REQUIRE(test("link.dds",out)==S::Result::Rejected);REQUIRE(test("hard.dds",out)==S::Result::Rejected);REQUIRE(reads==before);
    fs::remove(f.skin/"link.dds");fs::remove(f.skin/"hard.dds");
    file(f.skin/"bODY.dds",source);REQUIRE(S::Open(f.car,L"Red. 01",index,err));REQUIRE(test("body.dds",out)==S::Result::Rejected);REQUIRE(reads==before);
    fs::create_directory(f.car/"skins"/"RED. 01");REQUIRE(!S::Open(f.car,L"Red. 01",index,err));
    fs::create_directory_symlink(f.skin,f.car/"skins"/"alias");REQUIRE(!S::Open(f.car,L"alias",index,err));
#endif
    std::cout<<checks<<" skin lookup, bounded PNG and DDS checks passed\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
