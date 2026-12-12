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
#include "external_car_normal_repair.hpp"
#include "external_car_pbr_normal_math.hpp"
#include "external_car_kn5_gauges.hpp"
#include <map>

namespace OutRunVR::DinoSidecar {
namespace Kn5Detail {

// Never advance before validating the entire field, including on x86.
struct Reader {
    const std::uint8_t* cursor;
    std::size_t left;
    const std::uint8_t* take(std::size_t n) {
        Check(n<=left,"KN5_TRUNCATED");
        const auto* p=cursor;
        cursor+=n;left-=n;
        return p;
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
inline Vertex Place(const std::uint8_t* raw,const Matrix& world,const float* normal) {
    float v[11]{};
    for(unsigned i=0;i<11;++i) {
        v[i]=F32(raw+i*4u);
        Check(std::isfinite(v[i]) && std::abs(v[i])<=10000.f,"KN5_VERTEX_RANGE");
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
    unsigned index=MaxMaterials;
    bool checked=false;
};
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
    if(!w || !h || w>2048 || h>2048 || (w&(w-1)) || (h&(h-1)) ||
       (flags&0x881007u)!=0x1007u || ((flags&8u) && U32(d+20)!=2*w))
        return false;
    if(!(flags&0x20000u) && levels==0)levels=1;
    if(!levels || levels>12)return false;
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
    if(ParseDds(p.data,p.size,t,false,DdsSource::Kn5))return true;
    // A single-level DDS may omit DDSD_MIPMAPCOUNT and leave the field
    // zero. Normalize a bounded private copy only. ParseDds still verifies
    // the exact mip payload, dimensions, format and 2D-only restrictions.
    if(p.size<128 || p.size>128u+2048u*2048u*4u || U32(p.data+28)!=0 ||
       (U32(p.data+8)&0x21007u)!=0x1007u)return false;
    std::vector<std::uint8_t> copy(p.data,p.data+p.size);
    copy[28]=1;
    return ParseDds(copy.data(),copy.size(),t,false,DdsSource::Kn5);
}
struct Material {
    std::string diffuse;
    bool window=false,alpha=false,broken=false;
};
inline bool WindowName(const std::string& name) {
    for(const auto* key:{"windscreen","windshield","glass","window","vetro","vetri"})
        if(name.find(key)!=std::string::npos)return true;
    return false;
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
    Kn5Gauges::Profile* gauges=nullptr;
    std::map<std::string,Picture> pictures;
    std::vector<Material> materials;
    std::size_t gpuBytes=0;
    unsigned nodes=0,glassSwatch=MaxMaterials,opaqueSwatch=MaxMaterials;
    bool hasOpaque=false,hasWindow=false;
    float floorY=10.f;

    void charge(std::size_t bytes) {
        Check(bytes<=MaxGpuPayloadBytes-gpuBytes,"KN5_GPU_LIMIT");
        gpuBytes+=bytes;
    }
    unsigned publish(Texture&& t) {
        Check(model.textures.size()<MaxMaterials,"KN5_TEXTURE_LIMIT");
        charge(t.dds.size());
        model.textures.push_back(std::move(t));
        return static_cast<unsigned>(model.textures.size()-1);
    }
    unsigned texture(const Material& mat,bool glass) {
        if(!mat.diffuse.empty()) {
            auto it=pictures.find(mat.diffuse);
            Check(it!=pictures.end(),"KN5_MISSING_DIFFUSE");
            auto& p=it->second;
            if(!glass && p.index!=MaxMaterials)return p.index;
            if(!p.checked || !glass) {
                // Only a referenced txDiffuse is a colour map. txMaps is
                // NOT ORM; never reinterpret it as an OutRun material.
                Texture t;
                Check(p.size<=MaxGpuPayloadBytes-gpuBytes &&
                      ReadDiffuse(p,glass,t),"KN5_UNSUPPORTED_DDS");
                p.checked=true;
                if(!glass) {
                    p.index=publish(std::move(t));
                    return p.index;
                }
            }
        }
        auto& index=glass?glassSwatch:opaqueSwatch;
        if(index==MaxMaterials)index=publish(Swatch(glass));
        return index;
    }
    void tables() {
        const auto textures=r.count(1024);
        for(unsigned i=0;i<textures;++i) {
            r.word(); // KN5's in-use metadata, not a file location.
            auto key=r.token();
            const auto bytes=r.word();
            const Picture picture{r.take(bytes),bytes};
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
            mat.broken=shader=="ksbrokenglass";
            const auto blend=r.byte();
            Check(blend<=2,"KN5_BLEND");
            const bool tested=r.flag();
            mat.alpha=blend!=0 || tested;
            r.word(); // depth mode is not mapped to independent render states
            const auto values=r.count(256);
            for(unsigned j=0;j<values;++j) {
                r.token();
                for(unsigned k=0;k<10;++k)r.real();
            }
            const auto slots=r.count(64);
            for(unsigned j=0;j<slots;++j) {
                const auto slot=r.token();r.word();
                auto picture=r.token();
                if(slot=="txdiffuse") {
                    Check(mat.diffuse.empty() && !picture.empty(),"KN5_DIFFUSE_ID");
                    mat.diffuse=std::move(picture);
                }
            }
            materials.push_back(std::move(mat));
        }
    }
    void mesh(const Matrix& world,const std::string& name,bool active,bool skin,int owner) {
        r.flag(); // casts shadows
        const bool visible=r.flag(),transparent=r.flag();
        if(skin) {
            const auto bones=r.count(256);
            for(unsigned j=0;j<bones;++j){r.token();r.take(64);}
        }
        const auto n=r.count(65535);
        const auto* vb=r.take(std::size_t(n)*(skin?76u:44u));
        const auto count=r.count(MaxTriangles*3u);
        Check(count%3==0,"KN5_PARTIAL_TRIANGLE");
        const auto* ib=r.take(std::size_t(count)*2u);
        for(unsigned j=0;j<count;++j)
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
        Check(!skin,"KN5_VISIBLE_SKINNED_MESH");
        Check(n>=3 && count>=3,"KN5_EMPTY_MESH");
        Check(model.meshes.size()<MaxGroups && n<=MaxVertices-model.vertices &&
              count/3u<=MaxTriangles-model.triangles,"KN5_MODEL_LIMIT");
        charge(std::size_t(n)*sizeof(Vertex)+std::size_t(count)*2u);
        float normal[12]{};
        Check(ExternalCarPbrNormalMatrix(world.data(),normal),"KN5_SINGULAR_TRANSFORM");
        Mesh m;
        m.vertices.reserve(n);
        for(unsigned i=0;i<n;++i)m.vertices.push_back(Place(vb+i*44u,world,normal));
        m.indices.resize(count);
        for(unsigned i=0;i<count;++i)m.indices[i]=U16(ib+2u*i);
        if(Mirrored(world))
            for(unsigned i=0;i<count;i+=3u)std::swap(m.indices[i+1],m.indices[i+2]);
        Check(Drawable(m),"KN5_DEGENERATE_MESH");
        RepairExternalMeshNormals(m);
        IndexedMeshBounds bounds;
        Check(ComputeIndexedMeshBounds(m,bounds),"KN5_INDEXED_BOUNDS");
        floorY=(std::min)(floorY,bounds.low[1]);
        const bool glass=mat.window || WindowName(name);
        // Approximate other alpha/cutout surfaces with the sorted blended
        // pass. Decals cannot on their own satisfy the window requirement.
        const bool blended=glass || mat.alpha || transparent;
        m.name=(blended?"EXT_GLASS_":"EXT_OPAQUE_")+std::to_string(nodes);
        m.material=texture(mat,glass);
        if(owner>=0) {
            Check(!glass,"KN5_GAUGE_WINDOW_SURFACE");
            gauges->bind(owner,model);
        }
        hasOpaque|=!blended && owner<0;
        hasWindow|=glass;
        model.vertices+=n;model.triangles+=count/3u;
        model.meshes.push_back(std::move(m));
    }
    void node(const Matrix& parent,bool enabled,unsigned depth,int owner=-1) {
        Check(depth<=64 && ++nodes<=8192,"KN5_TREE_LIMIT");
        const auto kind=r.word();
        Check(kind>=1 && kind<=3,"KN5_NODE_KIND");
        const auto name=r.token();
        const auto children=r.count(8192);
        const bool active=r.flag() && enabled &&
            name.rfind("damage_glass",0)!=0 && name.rfind("rim_blur_",0)!=0;
        Matrix world=parent;
        if(kind==1)world=Transform(r,parent);
        if(gauges && active)owner=gauges->enter(name,kind,world,owner);
        if(kind!=1)mesh(world,name,active,kind==3,owner);
        for(unsigned i=0;i<children;++i)node(world,active,depth+1u,owner);
    }
public:
    Parser(const std::uint8_t* bytes,std::size_t size):r{bytes,size}{}
    Model read(Kn5Gauges::Profile* profile=nullptr) {
        gauges=profile;
        Check(std::memcmp(r.take(6),"sc6969",6)==0,"KN5_SIGNATURE");
        const auto version=r.word();
        Check(version==5 || version==6,"KN5_VERSION");
        if(version==6)r.word();
        tables();
        node(ToCar,true,0);
        Check(!r.left,"KN5_TRAILING_DATA");
        Check(hasOpaque,"KN5_NO_OPAQUE_BODY");
        Check(hasWindow,"KN5_NO_WINDOW");
        float lift=0;
        Check(ComputeExternalFloorLift(0.f,floorY,lift),"KN5_FLOOR_ENVELOPE");
        if(gauges)gauges->finish(model,gpuBytes,floorY);
        model.highQuality=true; // HQ buffer layout; no PBR claim
        return std::move(model);
    }
};
} // namespace Kn5Detail

// Transactional: bytes are borrowed only for this call. Never publish a
// partially parsed car or keep references into the caller's input buffer.
inline bool ParseExternalKn5(const std::uint8_t* bytes,std::size_t size,
                             Model& out,std::string& failure) {
    try {
        Kn5Detail::Check(bytes && size>=10 && size<=MaxSidecarBytes,"KN5_FILE_SIZE");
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
        Kn5Detail::Check(bytes && size>=10 && size<=MaxSidecarBytes,"KN5_FILE_SIZE");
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
} // namespace OutRunVR::DinoSidecar
