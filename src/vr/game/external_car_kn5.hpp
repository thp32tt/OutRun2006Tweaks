#pragma once
// Opt-in, CPU-only KN5 car reader. The caller supplies one authorized,
// unencrypted file; no file lookup, conversion/cache output, or mod code.
// Format reference: rhythmerc/open-ac 526d966f6f3d8f7ce745ed00fa46cf03583bc173,
// docs/formats/assetto_corsa.md and src/openac/formats/ac/kn5{,_model}.cpp.
/*
MIT License

Copyright (c) 2026 the open-ac contributors
Portions (src/openac/formats/ac) Copyright (c) 2026 Matthew Pulsipher and the GT4 Revisited contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/
#include "dino_external_sidecar.hpp"
#include "external_car_ground.hpp"
#include "external_car_kn5_resources.hpp"
#include "external_car_mesh_batch.hpp"
#include "external_car_normal_repair.hpp"
#include "external_car_pbr_normal_math.hpp"
#include "external_car_kn5_gauges.hpp"
#include <map>
#include <functional>
#include <bitset>
#include <string_view>

namespace OutRunVR::DinoSidecar {
enum class Kn5OverrideResult { Missing, Found, Rejected };
using Kn5TextureOverride=std::function<Kn5OverrideResult(
    std::string_view,std::vector<std::uint8_t>&,std::string&)>;
// Decoder injection keeps the CPU-only DDS/OVC readers independent of
// miniz. The manager opts in on its worker only. Counts refer to distinct
// material-referenced images, not the number of meshes or files present.
struct Kn5VisualImages {
    using Decode=bool(*)(const std::uint8_t*,std::size_t,std::vector<std::uint8_t>&);
    Decode decodePng=nullptr;
    bool skinRequested=false;
    unsigned references=0,skinMatches=0,embeddedPng=0;
};
namespace Kn5Detail {

// A KN5 is a container, not an upload. Its aggregate byte length must
// never be narrowed to a 32-bit buffer length. ReadAt is synchronous on
// the CPU worker; no pointer to the input survives a parse.
struct Input {
    using ReadAt=bool(*)(void*,std::uint64_t,std::uint8_t*,std::size_t);
    std::uint64_t length=0;
    void* context=nullptr;
    ReadAt readAt=nullptr;
};
// Validate each range before advancing, including on x86. Only small
// fields share a sliding window. VB, IB and referenced picture lifetimes
// are independent, so one lookup cannot invalidate the next one.
struct Reader {
    const std::uint8_t* memory=nullptr;
    Input file{};
    std::uint64_t left=0;
    std::vector<std::uint8_t> window{};
    std::uint64_t start=0;
    std::size_t valid=0;
    Reader(const std::uint8_t* bytes,std::size_t n):memory(bytes),file{n},left(n){}
    explicit Reader(Input source):file(source),left(file.length),window(65536u){}
    std::uint64_t skip(std::size_t n) {
        Check(n<=left,"KN5_TRUNCATED");
        const auto pos=file.length-left;
        left-=n;
        return pos;
    }
    const std::uint8_t* range(std::uint64_t pos,std::size_t n,
                             std::vector<std::uint8_t>& storage) const {
        Check(pos<=file.length && n<=file.length-pos,"KN5_TRUNCATED");
        if(memory)return memory+static_cast<std::size_t>(pos);
        storage.resize(n);
        Check(!n || file.readAt(file.context,pos,storage.data(),n),"KN5_RANGE_READ_FAILED");
        return storage.data();
    }
    const std::uint8_t* take(std::size_t n) {
        const auto pos=skip(n);
        if(memory)return memory+static_cast<std::size_t>(pos);
        Check(n<=window.size(),"KN5_FIELD_SIZE");
        if(pos<start || pos-start>valid || n>valid-(pos-start)) {
            start=pos;
            valid=static_cast<std::size_t>((std::min)(file.length-pos,
                                                    std::uint64_t(window.size())));
            Check(!valid || file.readAt(file.context,pos,window.data(),valid),"KN5_RANGE_READ_FAILED");
        }
        return window.data()+static_cast<std::size_t>(pos-start);
    }
    unsigned word(){return U32(take(4));}
    unsigned byte(){return *take(1);}
    bool flag(){
        const auto b=byte();Check(b<=1,"KN5_INVALID_FLAG");return b!=0;
    }
    unsigned count(unsigned limit) {
        const auto n=word();Check(n<=limit,"KN5_COUNT_LIMIT");return n;
    }
    float real() {
        const float f=F32(take(4));
        Check(std::isfinite(f),"KN5_NONFINITE");
        return f;
    }
    // Names are identifiers, never filesystem paths. Match ASCII slots and
    // picture references independent of locale; reject ambiguous NUL names.
    std::string token() {
        const auto n=count(512);
        std::string s(reinterpret_cast<const char*>(take(n)),n);
        for(auto& c:s) {
            Check(c!='\0',"KN5_INVALID_NAME");
            if(c>='A' && c<='Z')c=static_cast<char>(c+('a'-'A'));
        }
        return s;
    }
};

using Matrix=std::array<float,16>;
// AC metres: +X left, +Y up, +Z nose. OutRun aligned car-local frame:
// +X right, +Y up, +Z rear (tools/ferrari16/align_gear_overlay.py::axes).
// A half turn, NOT a reflection. Do not bake in the native floor/seat offset.
inline constexpr Matrix ToCar{{-1,0,0,0, 0,1,0,0, 0,0,-1,0, 0,0,0,1}};
inline Matrix Transform(Reader& r,const Matrix& parent) {
    Matrix local{},world{};
    for(auto& f:local)f=r.real();
    Check(local[3]==0 && local[7]==0 && local[11]==0 && local[15]==1,
          "KN5_NONAFFINE");
    // Row vectors: local, then all ancestors, then ToCar, exactly once.
    for(unsigned row=0;row<16;row+=4)for(unsigned col=0;col<4;++col) {
        double value=0;
        for(unsigned k=0;k<4;++k)value+=double(local[row+k])*parent[k*4+col];
        Check(std::isfinite(value) && std::abs(value)<=1e6,"KN5_MATRIX_RANGE");
        world[row+col]=static_cast<float>(value);
    }
    return world;
}
inline bool Mirrored(const Matrix& m) noexcept {
    const double a=m[0],b=m[1],c=m[2],d=m[4],e=m[5],f=m[6],g=m[8],h=m[9],i=m[10];
    return a*(e*i-f*h)+b*(f*g-d*i)+c*(d*h-e*g)<0;
}
// KN5 static vertices occupy 44 bytes: xyz, normal, uv, then tangent.xyz.
// OR's Vertex retains only the first 32 bytes (lighting derives its tangent
// basis independently). Consume/validate the entire byte span in mesh(), but
// do not reject a valid draw for undefined values in unused tangent channels.
struct VertexSite {
    unsigned node,count;
    std::uint64_t start;
};
// A few actual static AC meshes use a large constant UV coordinate on
// a duplicated vertex island. Wrapped samplers make an integer translation
// of the entire primitive invariant, including derivatives. Verify that
// all triangles touching that coordinate have *identical* values before
// admitting it; do not individually wrap varying coordinates.
inline bool ConstantWrappedUv(const std::uint8_t* vb,const std::uint8_t* ib,
                              unsigned n,unsigned count,unsigned axis) {
    std::vector<std::uint8_t> referenced(n,0);
    for(unsigned i=0;i<count;i+=3) {
        const auto a=U16(ib+i*2u),b=U16(ib+(i+1)*2u),c=U16(ib+(i+2)*2u);
        const auto x=F32(vb+a*44u+axis*4u),y=F32(vb+b*44u+axis*4u),z=F32(vb+c*44u+axis*4u);
        if(std::abs(x)>10000.f || std::abs(y)>10000.f || std::abs(z)>10000.f) {
            if(!std::isfinite(x) || x!=y || x!=z || std::abs(x)>65536.f)return false;
            referenced[a]=referenced[b]=referenced[c]=1;
        }
    }
    for(unsigned i=0;i<n;++i) {
        const auto x=F32(vb+i*44u+axis*4u);
        if(!std::isfinite(x) || (std::abs(x)>10000.f && !referenced[i]))return false;
    }
    return true;
}
inline Vertex Place(const std::uint8_t* raw,const Matrix& world,const float* normal,
                    const VertexSite& site,unsigned index,bool wrapU=false,bool wrapV=false) {
    float v[8]{};
    for(unsigned i=0;i<8;++i) {
        v[i]=F32(raw+i*4u);
        const bool finite=std::isfinite(v[i]);
        if(finite && std::abs(v[i])>10000.f && ((i==6 && wrapU)||(i==7 && wrapV)))
            v[i]=v[i]-std::floor(v[i]);
        if(!finite || std::abs(v[i])>10000.f) {
            // Deliberately numeric: the runtime's 96-character reason filter
            // rejects paths/long strings. No mesh names or local file paths.
            constexpr const char* fields[]={"PX","PY","PZ","NX","NY","NZ","U","V"};
            throw Rejection{std::string("KN5_VERTEX_RANGE_")+fields[i]+(finite?"_MAG_N":"_NF_N")+
                std::to_string(site.node)+"_V"+std::to_string(index)+"of"+std::to_string(site.count)+
                "_O"+std::to_string(site.start+44ull*index+4u*i)+"_B"+std::to_string(U32(raw+i*4u))+"_S44"};
        }
    }
    float p[3]{};
    double n[3]{};
    for(unsigned col=0;col<3;++col) {
        const double position=double(v[0])*world[col]+double(v[1])*world[4+col]+
            double(v[2])*world[8+col]+world[12+col];
        Check(std::isfinite(position) && std::abs(position)<=10.0,"KN5_CAR_ENVELOPE");
        p[col]=static_cast<float>(position);
        n[col]=double(v[3])*normal[col]+double(v[4])*normal[4+col]+
            double(v[5])*normal[8+col];
    }
    const double len=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
    Check(std::isfinite(len),"KN5_INVALID_NORMAL");
    const double scale=len>1e-12?1.0/len:0.0;
    return {p[0],p[1],p[2],static_cast<float>(n[0]*scale),static_cast<float>(n[1]*scale),
            static_cast<float>(n[2]*scale),v[6],v[7]};
}
inline bool Drawable(const Mesh& mesh) noexcept {
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        const auto& a=mesh.vertices[mesh.indices[i]];
        const auto& b=mesh.vertices[mesh.indices[i+1]];
        const auto& c=mesh.vertices[mesh.indices[i+2]];
        const double x=double(b.x)-a.x,y=double(b.y)-a.y,z=double(b.z)-a.z;
        const double u=double(c.x)-a.x,v=double(c.y)-a.y,w=double(c.z)-a.z;
        if(y*w!=z*v || z*u!=x*w || x*v!=y*u)return true;
    }
    return false;
}

struct Picture {
    const std::uint8_t* data;
    std::size_t size;
    unsigned index=Kn5MaxTextures;
    bool checked=false;
    std::uint64_t offset=0;
};
// Largest supported ordinary 2D DDS: 4096x4096 BGRA, complete mip chain.
// Reject a bogus multi-gigabyte selected blob before any allocation. This
// is a decoded image envelope only; unreferenced pictures are never copied.
inline Picture Materialize(const Reader& r,Picture p,std::vector<std::uint8_t>& scratch) {
    Check(p.size<=Kn5MaxPictureBytes,"KN5_PICTURE_ENVELOPE");
    if(!p.data)p.data=r.range(p.offset,p.size,scratch);
    return p;
}
// AC inner window A8L8 (open-ac docs/formats/assetto_corsa.md, Pictures).
// Validate all levels before substituting the neutral glass tint. Do not
// pass this non-colour format to the OutRun GPU uploader or accept it as paint.
inline bool ValidWindowA8L8(const Picture& p) {
    const auto* d=p.data;
    if(p.size<128 || std::memcmp(d,"DDS ",4)!=0 || U32(d+4)!=124 ||
       U32(d+76)!=32 || U32(d+80)!=0x20001u || U32(d+84)!=0 ||
       U32(d+88)!=16 || U32(d+92)!=0xffu || U32(d+96)!=0 ||
       U32(d+100)!=0 || U32(d+104)!=0xff00u || U32(d+112)!=0 ||
       U32(d+24)>1)return false;
    const auto flags=U32(d+8);
    unsigned w=U32(d+16),h=U32(d+12),levels=U32(d+28);
    if(!w || !h || w>Kn5MaxTextureEdge || h>Kn5MaxTextureEdge || (w&(w-1)) || (h&(h-1)) ||
       (flags&0x881007u)!=0x1007u || ((flags&8u) && U32(d+20)!=2*w))
        return false;
    if(!(flags&0x20000u) && levels==0)levels=1;
    if(!levels || levels>13)return false;
    std::size_t end=128;
    for(unsigned i=0;i<levels;++i) {
        end+=std::size_t(w)*h*2u;
        if(w==1 && h==1 && i+1<levels)return false;
        if(w>1)w>>=1;
        if(h>1)h>>=1;
    }
    return end==p.size;
}
inline bool ReadDiffuse(const Picture& p,bool glass,Texture& t) {
    if(glass && ValidWindowA8L8(p))return true;
    return ParseDds(p.data,p.size,t,false,DdsSource::Kn5);
}
// All callers have already bounded the complete unpacked mip chain.
inline Texture ArgbImage(const std::uint8_t* header,std::size_t bytes) {
    Texture t;
    t.width=U32(header+16);t.height=U32(header+12);
    t.mips=(std::max)(1u,U32(header+28));t.format=TextureFormat::ARGB32;
    t.dds.resize(bytes);
    std::copy_n(header,128,t.dds.data());
    auto put=[&](unsigned at,unsigned value){
        for(unsigned j=0;j<4;++j)t.dds[at+j]=std::uint8_t(value>>(8*j));
    };
    put(8,0x100fu|(t.mips>1?0x20000u:0));put(20,t.width*4u);put(28,t.mips);
    put(80,0x41);put(84,0);put(88,32);put(92,0xff0000);put(96,0xff00);put(100,0xff);
    put(104,0xff000000u);put(108,t.mips>1?0x401008u:0x1000u);
    return t;
}
// Visual mode keeps every authored A8L8 texel, including the smaller mips.
inline Texture ExpandWindowA8L8(const Picture& p,std::size_t budget) {
    const auto n=p.size-128u;
    Check(budget>=128 && n<=(budget-128)/2,"KN5_GPU_LIMIT");
    auto t=ArgbImage(p.data,128+n*2u);
    for(std::size_t j=0;j<n;j+=2) {
        auto* d=t.dds.data()+128+2*j;
        d[0]=d[1]=d[2]=p.data[128+j];d[3]=p.data[129+j];
    }
    return t;
}
inline std::uint64_t Dxt5Alpha(const std::uint8_t* pixels,unsigned (&a)[8]) noexcept {
    std::uint64_t codes=0;
    a[0]=pixels[0];a[1]=pixels[1];
    const unsigned divisor=a[0]>a[1]?7:5;
    for(unsigned k=1;k<divisor;++k)
        a[k+1]=((divisor-k)*a[0]+k*a[1])/divisor;
    if(divisor==5){a[6]=0;a[7]=255;}
    for(unsigned k=0;k<6;++k)codes|=std::uint64_t(pixels[2+k])<<(8*k);
    return codes;
}
// A 1- or 2-texel axis is legal in a DDS mip, but D3D9 CreateTexture
// requires BOTH DXT top-level dimensions to be multiples of four. Decode
// only affected KN5 visuals on the worker; retain authored dimensions and
// mip levels, not replicated/padded UVs. Valid 4x4+ chains stay compressed.
inline Texture ExpandShortBc(const Texture& source,std::size_t budget) {
    const bool bc1=source.format==TextureFormat::DXT1;
    Check((bc1||source.format==TextureFormat::DXT5)&&source.dds.size()>=128&&
          source.width&&source.height&&source.width<=Kn5MaxTextureEdge&&source.height<=Kn5MaxTextureEdge&&
          (source.width<4||source.height<4)&&source.mips&&source.mips<=13,"KN5_VISUAL_SUBBLOCK_EXTENT");
    const unsigned blockBytes=bc1?8u:16u;
    std::size_t total=128;
    for(unsigned i=0;i<source.mips;++i)
        total+=4u*(std::max)(1u,source.width>>i)*(std::max)(1u,source.height>>i);
    Check(total<=budget,"KN5_GPU_LIMIT");
    auto result=ArgbImage(source.dds.data(),total);
    std::size_t offset=128,base=128;
    for(unsigned i=0;i<source.mips;++i){
        const auto w=(std::max)(1u,source.width>>i),h=(std::max)(1u,source.height>>i);
        for(unsigned y=0;y<h;y+=4)for(unsigned x=0;x<w;x+=4){
            Check(Bounds(offset,blockBytes,source.dds.size()),"KN5_VISUAL_SUBBLOCK_EXTENT");
            const auto* block=source.dds.data()+offset;
            offset+=blockBytes;
            const auto* colors=block+(bc1?0:8);
            const bool cutout=bc1&&U16(colors)<=U16(colors+2);
            unsigned a[8]{};
            const auto codes=bc1?0:Dxt5Alpha(block,a);
            unsigned palette[4][3]{};
            for(unsigned j=0;j<2;++j) {
                const unsigned c=U16(colors+2*j),blue=c&31u,green=(c>>5)&63u,red=c>>11;
                palette[j][0]=(blue<<3)|(blue>>2);
                palette[j][1]=(green<<2)|(green>>4);
                palette[j][2]=(red<<3)|(red>>2);
            }
            for(unsigned k=0;k<3;++k) {
                const auto p=palette[0][k],q=palette[1][k];
                palette[2][k]=cutout?(p+q)/2:(p*2+q)/3;
                palette[3][k]=cutout?0u:(p+q*2)/3;
            }
            for(unsigned j=0;j<4&&y+j<h;++j)for(unsigned k=0;k<4&&x+k<w;++k){
                const auto index=(colors[4+j]>>(2*k))&3u;
                auto* out=result.dds.data()+base+4u*((y+j)*w+x+k);
                for(unsigned c=0;c<3;++c)out[c]=std::uint8_t(palette[index][c]);
                out[3]=std::uint8_t(bc1?(cutout&&index==3?0u:255u):a[(codes>>(3*(j*4+k)))&7u]);
            }
        }
        base+=4u*w*h;
    }
    Check(offset==source.dds.size()&&base==total,"KN5_VISUAL_SUBBLOCK_EXTENT");
    return result;
}
// A fully opaque diffuse on named window geometry can conceal the road.
// Inspect actual base-level texels, not BC endpoints/padding alone. This is
// an admission check, not a claim about what the user sees through the pane.
inline bool HasWindowAlpha(const Texture& t) noexcept {
    const auto* pixels=t.dds.data()+128;
    if(t.format==TextureFormat::ARGB32) {
        for(std::size_t j=0;j<std::size_t(t.width)*t.height;++j)
            if(pixels[j*4+3]<255)return true;
        return false;
    }
    const unsigned stride=t.format==TextureFormat::DXT1?8:16;
    for(unsigned y=0;y<t.height;y+=4)for(unsigned x=0;x<t.width;x+=4,pixels+=stride){
        if(t.format==TextureFormat::DXT1 && U16(pixels)>U16(pixels+2))continue;
        unsigned a[8]{};
        std::uint64_t codes=0;
        if(t.format==TextureFormat::DXT5){
            codes=Dxt5Alpha(pixels,a);
        }
        for(unsigned j=0;j<4 && y+j<t.height;++j)for(unsigned i=0;i<4 && x+i<t.width;++i){
            const auto k=j*4+i;
            if(t.format==TextureFormat::DXT1 && ((pixels[4+j]>>(i*2))&3u)==3u)return true;
            if(t.format==TextureFormat::DXT3 && ((pixels[k/2]>>(4*(k%2)))&15u)!=15u)return true;
            if(t.format==TextureFormat::DXT5 && a[(codes>>(3*k))&7u]!=255u)return true;
        }
    }
    return false;
}
struct Material {
    std::string diffuse,normal,maps,detail;
    AcMaterial::Params params;
    bool stockMirrorSurface=false,blackWindscreenTrim=false;
    bool window=false,alpha=false,broken=false,multiMap=false,alphaTested=false,blended=false;
};
// A rejected model can be untrusted: keep its filename useful in one log line.
inline std::string DiagnosticId(const std::string& id) {
    std::string safe=id.substr(0,128);
    for(char& c:safe)if(static_cast<unsigned char>(c)<32 || static_cast<unsigned char>(c)>126)c='?';
    return safe;
}
inline bool WindowName(const std::string& name) {
    for(const auto* key:{"windscreen","windshield","glass","window","vetro","vetri"})
        if(name.find(key)!=std::string::npos)return true;
    return false;
}

// Verified names and rig topology: open-ac b6a88e2d5, docs/formats/assetto_corsa.md,
// Models (Abarth lever & X-Bow boot). Never use substring "shift"/"gear" to
// excuse an unsupported skinned body, dashboard, steering wheel or occupant.
inline unsigned ShiftPart(const std::string& name) noexcept {
    return name=="geo_shift_sub0"?1u:name=="geo_shift_sub1"?2u:name=="guaina_cambio"?4u:0u;
}
inline bool ShiftGeometry(const std::uint8_t* vb,unsigned n,unsigned count,
                          unsigned bones,const Matrix& world) noexcept {
    if(n<3 || n>8192 || count<3 || count>49152 || !bones || bones>8)return false;
    std::array<double,3> low{},high{};
    for(unsigned i=0;i<n;++i){
        const auto* p=vb+76u*i;
        float f[19];
        for(unsigned j=0;j<19;++j){
            f[j]=F32(p+4*j);
            if(!std::isfinite(f[j]) || std::abs(f[j])>10000.f)return false;
        }
        // Parent-transformed bind extents only for identifying a small accessory.
        // Do not use this unskinned placement to generate any rendered vertices.
        for(unsigned axis=0;axis<3;++axis){
            const double pos=double(f[0])*world[axis]+double(f[1])*world[4+axis]+
                             double(f[2])*world[8+axis]+world[12+axis];
            if(!std::isfinite(pos)||std::abs(pos)>10.)return false;
            low[axis]=i?(std::min)(low[axis],pos):pos;
            high[axis]=i?(std::max)(high[axis],pos):pos;
        }
        float sum=0;
        for(unsigned j=0;j<4;++j){
            const float w=f[11+j],b=f[15+j];
            if(w<0.f||w>1.f||b!=std::floor(b)||b< -1.f||b>=float(bones)||
               (w>0.f&&b<0.f))return false;
            sum+=w;
        }
        if(std::abs(sum-1.f)>.025f)return false;
    }
    double diagonal2=0;
    for(unsigned j=0;j<3;++j){const double d=high[j]-low[j];diagonal2+=d*d;}
    return diagonal2>1.e-8 && diagonal2<=.65*.65;
}
inline bool StockMirrorGlass(const Material& m,const std::string& name,bool transparent,
                             const IndexedMeshBounds& bounds) {
    // Abarth GLOBAL_Specchio is reflective mirror coating, not a see-through
    // windscreen (open-ac, Materials/Mirrors). Require corroborating author
    // shader, opaque state, mirror node token AND small bounds, not "glass" alone.
    if(!m.stockMirrorSurface || m.alpha || transparent)return false;
    if(name.find("window")!=name.npos || name.find("windshield")!=name.npos ||
       name.find("windscreen")!=name.npos || name.find("vetro")!=name.npos)return false;
    bool mirror=false;
    for(auto i=std::size_t{0};i<name.size();){
        const auto j=name.find_first_of(" _.-",i);
        const auto token=std::string_view(name).substr(i,j==name.npos?j:j-i);
        mirror|=token=="mirror" || token=="specchio";
        if(j==name.npos)break;
        i=j+1;
    }
    double diagonal2=0;
    for(unsigned j=0;j<3;++j){const double d=bounds.high[j]-bounds.low[j];diagonal2+=d*d;}
    return mirror && diagonal2<=.60*.60;
}

// Authored F50 black windshield trim is a separate opaque reflective
// border around, not a substitute for, the true blended glass. Name alone
// is insufficient. Constrain it to the authored material, flags, diffuse
// map, and sparse projected geometry. The true glass is still required.
inline bool OpaqueWindscreenTrim(const Material& m,const std::string& name,bool transparent,
                                 const Mesh& mesh,const IndexedMeshBounds& bounds) {
    if(!m.blackWindscreenTrim || m.alpha || transparent || m.diffuse!="black.dds" ||
       !m.normal.empty() || !m.detail.empty() || !m.maps.empty() ||
       (name!="windscreen_int_black_gls" && name!="windscreen_ext_black_gls"))return false;
    unsigned a=0,b=1;
    double rectangle=0.;
    for(unsigned i=0;i<3;++i)for(unsigned j=i+1;j<3;++j){
        const double area=double(bounds.high[i]-bounds.low[i])*(bounds.high[j]-bounds.low[j]);
        if(area>rectangle){rectangle=area;a=i;b=j;}
    }
    if(rectangle<.05 || rectangle>8.)return false;
    double area=0.;
    for(std::size_t k=0;k<mesh.indices.size();k+=3){
        const auto p=mesh.vertices[mesh.indices[k]],q=mesh.vertices[mesh.indices[k+1]],
                   r=mesh.vertices[mesh.indices[k+2]];
        const float x[]{p.x,p.y,p.z},y[]{q.x,q.y,q.z},z[]{r.x,r.y,r.z};
        area+=.5*std::abs((double(y[a])-x[a])*(double(z[b])-x[b])-
                          (double(y[b])-x[b])*(double(z[a])-x[a]));
        if(area>.25*rectangle)return false;
    }
    return area>0.;
}

// The existing FFP pass uses both sides and texture alpha directly; a
// reflection map or shader opacity on real window geometry could otherwise
// block the driver's view. Use a faint neutral tint for these surfaces only.
// No window geometry is ever synthesized. Untouched untextured opaque
// materials use a neutral swatch instead of guessing AC shader parameters.
inline Texture Swatch(bool glass) {
    std::array<std::uint8_t,132> d{};
    auto put=[&](unsigned p,unsigned value){
        for(unsigned i=0;i<4;++i)d[p+i]=static_cast<std::uint8_t>(value>>(8*i));
    };
    std::memcpy(d.data(),"DDS ",4);
    put(4,124);put(8,0x2100fu);put(12,1);put(16,1);put(20,4);put(28,1);
    put(76,32);put(80,0x41);put(88,32);put(92,0xff0000u);put(96,0xff00u);
    put(100,0xffu);put(104,0xff000000u);put(108,0x1000u);
    put(128,glass?0x0aaac3d0u:0xffaaaaaau);
    Texture t;
    Check(ParseDds(d.data(),d.size(),t,false),"KN5_SWATCH_ERROR");
    return t;
}

class Parser {
    Reader r;
    Model model;
    const Kn5TextureOverride* overrides=nullptr; // non-null selects the visual profile
    Kn5VisualImages images{};
    struct ResolvedTexture { unsigned index;bool windowOnly,windowChecked; };
    std::map<std::string,ResolvedTexture> visualTextures;
    // A KN5 material may also occur on a transparent/opaque node or ordinary/window mesh.
    std::map<unsigned,unsigned> visualMaterials;
    Kn5Gauges::Profile* gauges=nullptr;
    std::map<std::string,Picture> pictures;
    std::vector<Material> materials;
    const std::size_t payloadBudget=Kn5ProcessBudget();
    std::size_t gpuBytes=0;
    unsigned seenShiftParts=0;
    unsigned nodes=0,glassSwatch=Kn5MaxTextures,opaqueSwatch=Kn5MaxTextures;
    bool hasOpaque=false,hasWindow=false,hasExterior=false;
    // Sibling HR and LR subtrees can appear in either order. Node indices
    // are stable across the two walks, including hidden and far-LOD nodes.
    std::bitset<8193> activeHrParents{};
    bool survey=false;
    float floorY=10.f;

    void requireBudget(std::size_t bytes) const {
        if(gpuBytes>payloadBudget || bytes>payloadBudget-gpuBytes)
            throw Rejection{"KN5_MEMORY_BUDGET_USED_"+std::to_string(gpuBytes)+
                            "_NEXT_"+std::to_string(bytes)+"_BUDGET_"+std::to_string(payloadBudget)};
    }
    void charge(std::size_t bytes) {
        requireBudget(bytes);
        gpuBytes+=bytes;
    }
    unsigned publish(Texture&& t) {
        Check(model.textures.size()<(overrides?Kn5MaxTextures:MaxMaterials),"KN5_TEXTURE_LIMIT");
        charge(t.dds.size());
        model.textures.push_back(std::move(t));
        return static_cast<unsigned>(model.textures.size()-1);
    }
    unsigned texture(const Material& mat,bool glass) {
        if(!mat.diffuse.empty()) {
            auto it=pictures.find(mat.diffuse);
            Check(it!=pictures.end(),"KN5_MISSING_DIFFUSE");
            auto& p=it->second;
            if(!glass && p.index!=Kn5MaxTextures)return p.index;
            if(!p.checked || !glass) {
                // Only a referenced txDiffuse is a colour map. txMaps is
                // NOT ORM; never reinterpret it as an OutRun material.
                Texture t;
                requireBudget(p.size);
                std::vector<std::uint8_t> scratch;
                Check(ReadDiffuse(Materialize(r,p,scratch),glass,t),"KN5_UNSUPPORTED_DDS");
                p.checked=true;
                if(!glass) {
                    p.index=publish(std::move(t));
                    return p.index;
                }
            }
        }
        auto& index=glass?glassSwatch:opaqueSwatch;
        if(index==Kn5MaxTextures)index=publish(Swatch(glass));
        return index;
    }
    unsigned visualTexture(const std::string& name,bool window) {
        auto it=visualTextures.find(name);
        if(it==visualTextures.end()){
            std::vector<std::uint8_t> replacement;
            std::string error;
            Kn5OverrideResult status=Kn5OverrideResult::Missing;
            // Do not construct paths from these identifiers. Only offer a
            // basename to the worker; its skin index decides permitted names
            // and extensions and returns Missing for non-matches. The stricter
            // config/LUT filename alphabet would incorrectly skip real skins.
            if(*overrides && !name.empty() && name.front()!='.' &&
               name.find_first_of("\\/:*?\"<>|")==std::string::npos){
                status=(*overrides)(name,replacement,error);
                if(status==Kn5OverrideResult::Rejected)
                    throw Rejection{error.empty()?"KN5_VISUAL_OVERRIDE_REJECTED":error};
            }
            Picture p{};
            if(status==Kn5OverrideResult::Found){
                p={replacement.data(),replacement.size()};
            }else{
                Check(status==Kn5OverrideResult::Missing,"KN5_VISUAL_OVERRIDE_STATUS");
                const auto embedded=pictures.find(name);
                if(embedded==pictures.end())throw Rejection{"KN5_VISUAL_MISSING_TEXTURE: "+DiagnosticId(name)};
                p=embedded->second;
            }
            requireBudget(p.size);
            std::vector<std::uint8_t> scratch,decoded;
            p=Materialize(r,p,scratch);
            // KN5 keys are identifiers, not reliable format indicators.
            // The worker already decoded external PNGs; never reinterpret
            // an invalid selected override as the embedded default.
            constexpr std::uint8_t magic[]{137,80,78,71,13,10,26,10};
            const bool png=status==Kn5OverrideResult::Missing && p.size>=sizeof(magic) &&
                           std::memcmp(p.data,magic,sizeof(magic))==0;
            if(png){
                auto bad=[&]{return Rejection{"KN5_VISUAL_UNSUPPORTED_PNG: "+DiagnosticId(name)};};
                if(!images.decodePng || p.size<33 ||
                   std::memcmp(p.data+12,"IHDR",4)!=0)throw bad();
                auto big=[](const std::uint8_t* d){
                    return (std::uint32_t(d[0])<<24)|(std::uint32_t(d[1])<<16)|
                           (std::uint32_t(d[2])<<8)|d[3];
                };
                const auto w=big(p.data+16),h=big(p.data+20);
                if(!w || !h || w>Kn5MaxTextureEdge || h>Kn5MaxTextureEdge ||
                   (w&(w-1)) || (h&(h-1)))throw bad();
                const std::size_t expanded=128u+4u*std::size_t(w)*h;
                requireBudget(expanded); // before allocating or inflating on x86
                if(!images.decodePng(p.data,p.size,decoded) || decoded.size()!=expanded)
                    throw bad();
                p={decoded.data(),decoded.size()};
                std::vector<std::uint8_t>().swap(scratch);
            }
            Check(p.size>=128,"KN5_VISUAL_TEXTURE_SIZE");
            const bool windowOnly=ValidWindowA8L8(p);
            Check(!windowOnly||window,"KN5_VISUAL_A8L8_WINDOW_ONLY");
            Texture t;
            if(windowOnly){
                requireBudget(128u+(p.size-128u)*2u);
                t=ExpandWindowA8L8(p,payloadBudget-gpuBytes);
            }
            else if(!ParseDds(p.data,p.size,t,false,DdsSource::Kn5Visual))
                throw Rejection{"KN5_VISUAL_UNSUPPORTED_DDS: "+DiagnosticId(name)};
            if((t.width<4||t.height<4)&&(t.format==TextureFormat::DXT1||t.format==TextureFormat::DXT5))
                t=ExpandShortBc(t,payloadBudget-gpuBytes);
            it=visualTextures.emplace(name,ResolvedTexture{publish(std::move(t)),windowOnly,false}).first;
            ++images.references;
            images.skinMatches+=unsigned(status==Kn5OverrideResult::Found);
            images.embeddedPng+=unsigned(png);
        }
        auto& cached=it->second;
        Check(!cached.windowOnly||window,"KN5_VISUAL_A8L8_WINDOW_ONLY");
        if(window&&!cached.windowChecked){
            Check(HasWindowAlpha(model.textures[cached.index]),"KN5_VISUAL_WINDOW_FULLY_OPAQUE");
            cached.windowChecked=true;
        }
        return cached.index;
    }
    unsigned appendMaterial(const AcMaterial::Material& desc) {
        Check(model.acMaterials.size()<MaxGroups,"KN5_VISUAL_MATERIAL_LIMIT");
        const auto index=static_cast<unsigned>(model.acMaterials.size());
        model.acMaterials.push_back(desc);
        return index;
    }
    unsigned visualMaterial(unsigned id,bool window,bool blended) {
        const auto key=id*4u+unsigned(window)*2u+unsigned(blended);
        const auto it=visualMaterials.find(key);
        if(it!=visualMaterials.end())return it->second;
        const auto& source=materials[id];
        AcMaterial::Material d;
        d.params=source.params;d.blended=blended;d.alphaTested=source.alphaTested;
        if(!source.diffuse.empty())d.diffuse=visualTexture(source.diffuse,window);
        else {
            auto& index=window?glassSwatch:opaqueSwatch;
            if(index==Kn5MaxTextures)index=publish(window?Swatch(true):Kn5GearDetail::SolidInk({{255,255,255}}));
            d.diffuse=index;
        }
        if(!source.normal.empty())d.normal=visualTexture(source.normal,false);
        // txMaps is specular/exponent/reflection, NOT AO/roughness/metalness.
        if(source.multiMap && !source.maps.empty())d.maps=visualTexture(source.maps,false);
        if(source.multiMap && source.params.useDetail && !source.detail.empty())
            d.detail=visualTexture(source.detail,false);
        return visualMaterials.emplace(key,appendMaterial(d)).first->second;
    }
    void tables() {
        const auto textures=r.count(1024);
        for(unsigned i=0;i<textures;++i) {
            r.word(); // KN5's in-use metadata, not a file location.
            auto key=r.token();
            const auto bytes=r.word();
            Picture picture{nullptr,bytes};
            picture.offset=r.skip(bytes);
            Check(!key.empty() && pictures.emplace(std::move(key),picture).second,
                  "KN5_PICTURE_ID");
        }
        const auto count=r.count(1024);
        Check(count!=0,"KN5_NO_MATERIALS");
        materials.reserve(count);
        for(unsigned i=0;i<count;++i) {
            Material mat;
            const auto name=r.token(),shader=r.token();
            mat.window=shader=="kswindscreen" || WindowName(name);
            mat.stockMirrorSurface=name=="global_specchio" && shader=="ksperpixelreflection";
            mat.blackWindscreenTrim=name=="black_gls" && shader=="ksperpixelreflection";
            mat.broken=shader=="ksbrokenglass";
            mat.multiMap=shader.rfind("ksperpixelmultimap",0)==0;
            const auto blend=r.byte();
            Check(blend<=2,"KN5_BLEND");
            const bool tested=r.flag();
            mat.alpha=blend!=0 || tested;
            mat.alphaTested=tested||blend==2;
            mat.blended=blend==1;
            r.word(); // depth mode is not mapped to independent render states
            const auto values=r.count(256);
            for(unsigned j=0;j<values;++j) {
                const auto key=r.token();
                float v[10]{};
                for(float& f:v)f=r.real();
                if(overrides){
                    AcMaterial::SetScalar(mat.params,key,v[0]);
                    if(key=="ksemissive"){
                        // The populated float4 RGB takes precedence over float3, then float2.
                        const float* c=v+3;
                        if(v[6]!=0 || v[7]!=0 || v[8]!=0)c=v+6;
                        else if(v[3]==0 && v[4]==0 && v[5]==0) {
                            AcMaterial::SetEmission(mat.params,v[1],v[2],0);continue;
                        }
                        AcMaterial::SetEmission(mat.params,c[0],c[1],c[2]);
                    }
                }
            }
            const auto slots=r.count(64);
            for(unsigned j=0;j<slots;++j) {
                const auto slot=r.token();r.word();
                auto picture=r.token();
                std::string* target=nullptr;
                if(slot=="txdiffuse")target=&mat.diffuse;
                else if(overrides && slot=="txnormal")target=&mat.normal;
                else if(overrides && slot=="txmaps" && mat.multiMap)target=&mat.maps;
                else if(overrides && slot=="txdetail" && mat.multiMap && mat.params.useDetail)
                    target=&mat.detail;
                if(target){
                    Check(target->empty() && !picture.empty(),
                          slot=="txdiffuse"?"KN5_DIFFUSE_ID":"KN5_VISUAL_SLOT_ID");
                    *target=std::move(picture);
                }
            }
            materials.push_back(std::move(mat));
        }
    }
    void mesh(const Matrix& world,const std::string& name,bool active,bool skin,int owner,unsigned children,
              bool cabin,unsigned hrParent) {
        r.flag(); // casts shadows
        const bool visible=r.flag(),transparent=r.flag();
        const auto part=(!survey&&skin&&overrides&&active&&visible)?ShiftPart(name):0u;
        unsigned bones=0,shiftBones=0;
        bool validRig=true;
        if(skin) {
            bones=r.count(256);
            std::array<std::string,8> names{};
            for(unsigned j=0;j<bones;++j){
                auto bone=r.token();
                const auto* matrix=r.take(64);
                if(!part||bones>names.size())continue;
                if(bone.empty()||std::find(names.begin(),names.begin()+j,bone)!=names.begin()+j)
                    validRig=false;
                shiftBones|=bone=="bone_shift_1"?1u:bone=="bone_shift_2"?2u:0u;
                names[j]=std::move(bone);
                for(unsigned k=0;k<16;++k){
                    const float f=F32(matrix+k*4);
                    if(!std::isfinite(f)||std::abs(f)>1000.f||
                       ((k==3||k==7||k==11)&&std::abs(f)>1.e-5f)||
                       (k==15&&std::abs(f-1.f)>1.e-5f))validRig=false;
                }
            }
        }
        const auto n=r.count(65535);
        const auto vertexBytes=std::size_t(n)*(skin?76u:44u);
        const auto vertexOffset=r.skip(vertexBytes);
        const auto count=r.count(MaxTriangles*3u);
        Check(count%3==0,"KN5_PARTIAL_TRIANGLE");
        const auto indexBytes=std::size_t(count)*2u;
        const auto indexOffset=r.skip(indexBytes);
        std::vector<std::uint8_t> rawIndices;
        const auto* ib=survey?nullptr:r.range(indexOffset,indexBytes,rawIndices);
        if(!survey)for(unsigned j=0;j<count;++j)
            Check(U16(ib+j*2u)<n,"KN5_INDEX");
        const auto id=r.word();
        Check(id<materials.size(),"KN5_MATERIAL");
        const auto& mat=materials[id];
        r.word(); // layer
        const float lodIn=r.real();
        r.real(); // lodOut: only the nearest view of the selected file
        bool renderable=true;
        if(!skin) {
            for(unsigned j=0;j<4;++j)r.real();
            renderable=r.flag();
        }
        if(!active || !visible || !renderable || mat.broken || lodIn>0.f)return;
        // Only managed KN5 visuals use AcMaterial::PixelHlsl. Its diffuse
        // maps are UNORM (DXT1/3/5 or ARGB32) and alpha <= c1.w is discarded.
        // A saturated cutout can prove neither HR cabin nor exterior coverage.
        // Still validate and retain the mesh and material during the full walk.
        const bool clipped=overrides && mat.alphaTested && mat.params.alphaRef==1.f;
        if(survey){
            // Empty, hidden, far-LOD or transparent-only HR placeholders
            // cannot veto a real LR cabin in the same transform.
            if(hrParent && !skin && n>=3 && count>=3 && !transparent && !clipped &&
               !mat.blended && !mat.window && !WindowName(name))
                activeHrParents.set(hrParent);
            return;
        }
        std::vector<std::uint8_t> rawVertices;
        const auto* vb=r.range(vertexOffset,vertexBytes,rawVertices);
        if(skin){
            if(!overrides)throw Rejection{"KN5_VISIBLE_SKINNED_MESH"};
            if(!part)throw Rejection{"KN5_VISIBLE_SKINNED_MESH: "+DiagnosticId(name)};
            if((seenShiftParts&part) || owner>=0 || children || transparent || mat.alpha || mat.window ||
               !validRig || (part!=4u && (bones!=2 || shiftBones!=3)) ||
               !ShiftGeometry(vb,n,count,bones,world))
                throw Rejection{"KN5_SHIFT_ACCESSORY_NOT_OMITTABLE: "+DiagnosticId(name)};
            seenShiftParts|=part;++model.acSkippedShiftParts;
            return; // no posed mesh, no gauge binding, no credit for a body or window
        }
        Check(n>=3 && count>=3,"KN5_EMPTY_MESH");
        Check(n<=MaxVertices-model.vertices &&
              count/3u<=MaxTriangles-model.triangles,"KN5_MODEL_LIMIT");
        // Source and GPU indices are 16-bit, but the retained mesh uses uint32.
        charge(std::size_t(n)*sizeof(Vertex)+std::size_t(count)*sizeof(std::uint32_t));
        float normal[12]{};
        Check(ExternalCarPbrNormalMatrix(world.data(),normal),"KN5_SINGULAR_TRANSFORM");
        Mesh m;
        m.vertices.reserve(n);
        const VertexSite site{nodes,n,vertexOffset};
        // The managed material shader samples all ordinary maps with WRAP.
        // Scaled detail UVs may not share that period: do not repair them.
        bool wrapU=false,wrapV=false;
        if(overrides && (!mat.params.useDetail || mat.detail.empty())) {
            for(unsigned i=0;i<n && !(wrapU&&wrapV);++i) {
                if(std::abs(F32(vb+i*44u+24u))>10000.f)wrapU=true;
                if(std::abs(F32(vb+i*44u+28u))>10000.f)wrapV=true;
            }
            if(wrapU)wrapU=ConstantWrappedUv(vb,ib,n,count,6);
            if(wrapV)wrapV=ConstantWrappedUv(vb,ib,n,count,7);
        }
        for(unsigned i=0;i<n;++i)m.vertices.push_back(Place(vb+i*44u,world,normal,site,i,wrapU,wrapV));
        m.indices.resize(count);
        for(unsigned i=0;i<count;++i)m.indices[i]=U16(ib+2u*i);
        if(Mirrored(world))
            for(unsigned i=0;i<count;i+=3u)std::swap(m.indices[i+1],m.indices[i+2]);
        Check(Drawable(m),"KN5_DEGENERATE_MESH");
        RepairExternalMeshNormals(m);
        IndexedMeshBounds bounds;
        Check(ComputeIndexedMeshBounds(m,bounds),"KN5_INDEXED_BOUNDS");
        floorY=(std::min)(floorY,bounds.low[1]);
        const bool candidateGlass=mat.window || WindowName(name);
        const bool mirror=overrides && StockMirrorGlass(mat,name,transparent,bounds);
        const bool trim=overrides && OpaqueWindscreenTrim(mat,name,transparent,m,bounds);
        const bool glass=candidateGlass && !mirror && !trim;
        // Approximate other alpha/cutout surfaces with the sorted blended
        // pass. Decals cannot on their own satisfy the window requirement.
        const bool blended=glass || (overrides?mat.blended:mat.alpha) || transparent;
        m.name=(blended?"EXT_GLASS_":"EXT_OPAQUE_")+std::to_string(nodes);
        m.material=overrides?visualMaterial(id,glass,blended):texture(mat,glass);
        if(owner>=0) {
            Check(!glass,"KN5_GAUGE_WINDOW_SURFACE");
            gauges->bind(owner,model);
        }
        const bool bodyCandidate=!blended && !mirror && !trim && owner<0;
        hasOpaque|=bodyCandidate;
        hasExterior|=bodyCandidate && !cabin && !clipped;
        hasWindow|=glass;
        model.vertices+=n;model.triangles+=count/3u;
        model.meshes.push_back(std::move(m));
    }
    void node(const Matrix& parent,bool enabled,unsigned depth,int owner=-1,
              unsigned parentId=0,bool cabin=false,unsigned hrParent=0) {
        Check(depth<=64 && ++nodes<=8192,"KN5_TREE_LIMIT");
        const auto nodeId=nodes;
        const auto kind=r.word();
        Check(kind>=1 && kind<=3,"KN5_NODE_KIND");
        const auto name=r.token();
        const auto children=r.count(8192);
        bool active=r.flag() && enabled &&
            name.rfind("damage_glass",0)!=0 && name.rfind("rim_blur_",0)!=0;
        if(overrides && active && kind==1){
            if(name=="cockpit_hr"){
                cabin=true;hrParent=parentId;
            }else if(name=="cockpit_lr"){
                cabin=true;hrParent=0;
                if(!survey && activeHrParents.test(parentId))active=false;
            }
        }
        Matrix world=parent;
        if(kind==1)world=Transform(r,parent);
        if(!survey && gauges && active)owner=gauges->enter(name,kind,world,owner);
        if(kind!=1)mesh(world,name,active,kind==3,owner,children,cabin,hrParent);
        for(unsigned i=0;i<children;++i)node(world,active,depth+1u,owner,nodeId,cabin,hrParent);
    }
public:
    Parser(const std::uint8_t* bytes,std::size_t size,const Kn5TextureOverride* source=nullptr)
        :r{bytes,size},overrides(source){}
    Parser(Input input,const Kn5TextureOverride* source):r(input),overrides(source){}
    Model read(Kn5Gauges::Profile* profile=nullptr,Kn5VisualImages* request=nullptr) {
        if(request && overrides){
            images.decodePng=request->decodePng;
            images.skinRequested=request->skinRequested;
        }
        gauges=profile;
        Check(std::memcmp(r.take(6),"sc6969",6)==0,"KN5_SIGNATURE");
        const auto version=r.word();
        Check(version==5 || version==6,"KN5_VERSION");
        if(version==6)r.word();
        tables();
        if(overrides){
            // Metadata only: skip VB/IB ranges, pictures, overrides, gauge
            // binding and resource charges. Second pass still validates all
            // indices, even on unselected meshes. Same verified input handle.
            const auto tree=r.left;
            survey=true;node(ToCar,true,0);survey=false;
            nodes=0;r.left=tree;
        }
        node(ToCar,true,0);
        Check(!r.left,"KN5_TRAILING_DATA");
        Check(hasOpaque,"KN5_NO_OPAQUE_BODY");
        Check(hasWindow,"KN5_NO_WINDOW");
        // Necessary, not sufficient, evidence for a whole car: a dashboard
        // in a named cabin cannot count as a replacement exterior.
        Check(!overrides || hasExterior,"KN5_NO_EXTERIOR_BODY");
        float lift=0;
        Check(ComputeExternalFloorLift(0.f,floorY,lift),"KN5_FLOOR_ENVELOPE");
        // Source nodes are already bounded by the tree/geometry checks.
        // Enforce the stereo draw-array capacity on actual submissions, not
        // on source fragments. Never merge glass, animatees or material changes.
        model.highQuality=true;
        const auto capacity=MaxGroups-(gauges?gauges->extraGroups():0u);
        if(model.meshes.size()>capacity)BatchExternalOpaqueMeshes(model);
        if(model.meshes.size()>capacity)
            throw Rejection{"KN5_DRAW_GROUPS_"+std::to_string(model.meshes.size())+
                            "_CAPACITY_"+std::to_string(capacity)};
        if(gauges){
            const auto firstGlyph=model.meshes.size();
            gauges->finish(model,gpuBytes,floorY,payloadBudget,overrides?Kn5MaxTextures:MaxMaterials);
            if(overrides && firstGlyph<model.meshes.size()){
                // Generated gear and optional digital speed glyphs each
                // retain their own authored ink. Map the helper texture ID
                // to a single unlit visual material per distinct ink.
                std::map<unsigned,unsigned> inks;
                for(auto i=firstGlyph;i<model.meshes.size();++i){
                    const auto textureId=model.meshes[i].material;
                    Check(textureId<model.textures.size(),"KN5_VISUAL_GEAR_TEXTURE");
                    auto it=inks.find(textureId);
                    if(it==inks.end()){
                        AcMaterial::Material ink;
                        ink.diffuse=textureId;ink.params.ambient=1.f;ink.params.diffuse=0.f;
                        it=inks.emplace(textureId,appendMaterial(ink)).first;
                    }
                    model.meshes[i].material=it->second;
                }
            }
        }
        model.acVisual=overrides!=nullptr;
        if(request && overrides)*request=images; // publish only on whole-model success
        return std::move(model);
    }
};
} // namespace Kn5Detail

// Live KN5 path. Overrides == nullptr retains the non-manager F50 route.
// Keep out transactional even if a later seek encounters truncated data.
inline bool ParseExternalKn5Stream(Kn5Detail::Input source,Model& out,
                                   std::string& failure,const Kn5DataFiles& files,
                                   const Kn5TextureOverride* overrides=nullptr,
                                   Kn5VisualImages* images=nullptr,
                                   Kn5Gauges::ManagerDials* managerDials=nullptr) {
    try {
        Kn5Detail::Check(source.readAt && source.length>=10,"KN5_FILE_SIZE");
        // Explicit manager opt-in only. Keep strict streams and memory APIs
        // unchanged; never retry a body after a validation or I/O failure.
        Kn5Gauges::Profile profile(files,overrides && managerDials);
        out=Kn5Detail::Parser(source,overrides).read(&profile,images);
        if(managerDials)*managerDials=profile.managerDials();
        failure.clear();
        return true;
    } catch(const Kn5Detail::Rejection& e) {
        failure=e.reason;
    } catch(...) {
        failure="KN5_RESOURCE";
    }
    return false;
}
// Transactional: bytes are borrowed only for this call. Never publish a
// partially parsed car or keep references into the caller's input buffer.
inline bool ParseExternalKn5(const std::uint8_t* bytes,std::size_t size,
                             Model& out,std::string& failure) {
    try {
        Kn5Detail::Check(bytes && size>=10,"KN5_FILE_SIZE");
        out=Kn5Detail::Parser(bytes,size).read();
        failure.clear();
        return true;
    } catch(const Kn5Detail::Rejection& e) {
        failure=e.reason;
    } catch(...) {
        failure="KN5_RESOURCE";
    }
    return false;
}
// The live profile requires both authored instrument subtrees. Never
// downgrade a failed live request to static KN5 or mix it with OVC bindings.
inline bool ParseExternalKn5(const std::uint8_t* bytes,std::size_t size,
                             Model& out,std::string& failure,const Kn5DataFiles& files) {
    try {
        Kn5Detail::Check(bytes && size>=10,"KN5_FILE_SIZE");
        Kn5Gauges::Profile profile(files);
        out=Kn5Detail::Parser(bytes,size).read(&profile);
        failure.clear();
        return true;
    } catch(const Kn5Detail::Rejection& e) {
        failure=e.reason;
    } catch(...) {
        failure="KN5_RESOURCE";
    }
    return false;
}
// Explicit visual opt-in. Missing skin entries try the embedded source;
// an explicitly rejected/read-but-invalid replacement never falls through.
inline bool ParseExternalKn5Visual(const std::uint8_t* bytes,std::size_t size,
                                   Model& out,std::string& failure,const Kn5DataFiles& files,
                                   const Kn5TextureOverride& overrides={},
                                   Kn5VisualImages* images=nullptr) {
    try {
        Kn5Detail::Check(bytes && size>=10,"KN5_FILE_SIZE");
        Kn5Gauges::Profile profile(files);
        out=Kn5Detail::Parser(bytes,size,&overrides).read(&profile,images);
        failure.clear();
        return true;
    } catch(const Kn5Detail::Rejection& e){
        failure=e.reason;
    } catch(...){
        failure="KN5_RESOURCE";
    }
    return false;
}
} // namespace OutRunVR::DinoSidecar
