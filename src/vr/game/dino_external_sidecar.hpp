#pragma once
// OutRun VR native-PMT-free cockpit sidecars.
// V1 128px BC1, V2 HQ DDS, V3 PBR and V4 PBR + animated dashboard bindings.
// All offsets and counts are validated before GPU allocation.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>
#include "external_car_dashboard.hpp"
#include "external_car_ac_material.hpp"

namespace OutRunVR::DinoSidecar {
constexpr unsigned Groups=70, Materials=19, Vertices=21100, Triangles=38992;
constexpr unsigned DdsSize=11136;
constexpr std::size_t MaxSidecarBytes=128u*1024u*1024u;
constexpr std::size_t MaxGpuPayloadBytes=112u*1024u*1024u;
constexpr unsigned MaxGroups=512,MaxMaterials=128,MaxVertices=1000000,MaxTriangles=2000000;
enum class TextureFormat : std::uint8_t { DXT1,DXT5,ARGB32,DXT3 };
struct Vertex {float x,y,z,nx,ny,nz,u,v;};
static_assert(sizeof(Vertex)==32,"Dino fixed function vertex stride");
struct Mesh {
    std::string name;
    unsigned material=0;
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    bool index32=false;
};
// Bounds of the vertex stream actually referenced by DrawIndexedPrimitive.
// Unused exported vertices must not lift the car or move the glass sort key.
struct IndexedMeshBounds final {
    std::array<float,3> low{},high{};
};
inline bool ComputeIndexedMeshBounds(const Mesh& mesh,
                                     IndexedMeshBounds& out) noexcept {
    if(mesh.indices.empty())return false;
    IndexedMeshBounds bounds{};
    bool first=true;
    for(const auto index:mesh.indices) {
        if(index>=mesh.vertices.size())return false;
        const auto& v=mesh.vertices[index];
        const std::array<float,3> p{{v.x,v.y,v.z}};
        for(unsigned k=0;k<3;++k) {
            if(!std::isfinite(p[k]))return false;
            bounds.low[k]=first?p[k]:(std::min)(bounds.low[k],p[k]);
            bounds.high[k]=first?p[k]:(std::max)(bounds.high[k],p[k]);
        }
        first=false;
    }
    out=bounds;
    return true;
}
struct Texture {
    std::vector<std::uint8_t> dds;
    unsigned width=0,height=0,mips=0;
    TextureFormat format=TextureFormat::DXT1;
};
// V3 OVC material data; ORM = occlusion(R), roughness(G), metallic(B).
// DDS maps are optional and are validated using the same bounded parser as albedo.
struct PbrMaterial {
    Texture normal,orm;
    // No ORM: opaque nonmetal by default. Packed ORM uses unity multipliers.
    float roughness=0.75f,metallic=0.0f,normalScale=1.0f;
    bool ormAoOnly=false; // CPU worker classification, not serialized
};
struct Model {
    std::vector<Mesh> meshes;
    std::vector<Texture> textures;
    std::vector<PbrMaterial> pbrMaterials;
    std::vector<AcMaterial::Material> acMaterials;
    bool acVisual=false;
    unsigned acSkippedShiftParts=0; // read-only warning: recognized dynamic cosmetics, deliberately not drawn
    std::vector<DashboardBinding> dashboardBindings;
    unsigned vertices=0,triangles=0;
    bool highQuality=false,pbrEnabled=false,dashboardEnabled=false;
};
inline unsigned U32(const std::uint8_t* p) noexcept {
    return unsigned(p[0])|(unsigned(p[1])<<8)|(unsigned(p[2])<<16)|(unsigned(p[3])<<24);
}
inline unsigned U16(const std::uint8_t* p) noexcept {return unsigned(p[0])|(unsigned(p[1])<<8);}
inline float F32(const std::uint8_t* p) noexcept {
    const std::uint32_t bits=U32(p);
    float value=0;
    std::memcpy(&value,&bits,sizeof(value));
    return value;
}
inline bool Bounds(std::size_t p,std::size_t n,std::size_t limit) noexcept {
    return p<=limit && n<=limit-p;
}
// Exact IEEE CRC32, table generated at compile time. Large OVC assets are
// parsed on the worker; do not pay eight polynomial steps per byte.
constexpr std::array<std::uint32_t,256> MakeOvcCrc32Table() noexcept {
    std::array<std::uint32_t,256> table{};
    for(unsigned i=0;i<table.size();++i){
        std::uint32_t c=i;
        for(unsigned bit=0;bit<8;++bit)c=(c>>1)^(0xedb88320u&(0u-(c&1u)));
        table[i]=c;
    }
    return table;
}
inline constexpr auto OvcCrc32Table=MakeOvcCrc32Table();
inline unsigned Crc32(const std::uint8_t* p,std::size_t size) noexcept {
    std::uint32_t c=0xffffffffu;
    for(std::size_t i=0;i<size;++i)c=(c>>8)^OvcCrc32Table[(c^p[i])&0xffu];
    return ~c;
}
// KN5 visuals share the DDS verifier but must not loosen the OVC wire format.
// One texture per shader slot per live draw, plus two tints and gear ink.
constexpr unsigned Kn5MaxTextures=4u*MaxGroups+3u,Kn5MaxTextureEdge=4096u;
constexpr std::size_t Kn5MaxPictureBytes=128u+4u*(4u*Kn5MaxTextureEdge*Kn5MaxTextureEdge-1u)/3u;
enum class DdsSource { Ovc,Kn5,Kn5Visual };
inline bool ParseDds(const std::uint8_t* d,std::size_t size,Texture& out,bool legacy,
                     DdsSource source=DdsSource::Ovc) {
    if(!d || size<128 || std::memcmp(d,"DDS ",4)!=0 ||
       U32(d+4)!=124 || U32(d+76)!=32 || U32(d+12)==0 || U32(d+16)==0)
        return false;
    // CreateTexture uploads a 2D resource, never a cube or volume.
    // Reject even a single-face/slice payload with a recomputed OVC CRC.
    if((U32(d+112)&0x0020fe00u)!=0u || (U32(d+8)&0x00800000u)!=0u ||
       U32(d+24)>1u)return false;
    const unsigned width=U32(d+16),height=U32(d+12);
    const bool visual=source==DdsSource::Kn5Visual && !legacy;
    const bool kn5=visual || (source==DdsSource::Kn5 && !legacy);
    const unsigned maxEdge=kn5?Kn5MaxTextureEdge:2048u;
    if(width>maxEdge || height>maxEdge ||
       (width&(width-1))!=0 || (height&(height-1))!=0)
        return false;
    // A KN5 single-level image can omit DDSD_MIPMAPCOUNT. Validate the
    // exact payload first, then normalize only the retained copy, not a
    // second temporary copy of a potentially 64 MiB skin.
    const bool omitted=kn5 && !U32(d+28) && (U32(d+8)&0x21007u)==0x1007u;
    const unsigned mip=omitted?1u:U32(d+28);
    const unsigned maxDim=width>height?width:height;
    unsigned fullMips=1;
    for(unsigned dim=maxDim;dim>1;dim>>=1)++fullMips;
    if(!mip || mip>fullMips)return false;
    TextureFormat format;
    bool redFirst=false,noAlpha=false;
    unsigned blockBytes=0;
    if(U32(d+84)==0x31545844u) {format=TextureFormat::DXT1;blockBytes=8;}
    else if(U32(d+84)==0x35545844u) {format=TextureFormat::DXT5;blockBytes=16;}
    else if(kn5 && U32(d+84)==0x33545844u) {
        // Native BC2, explicit alpha (not premultiplied DXT2). The existing
        // OVC profiles must not silently acquire a new accepted format.
        const auto flags=U32(d+8);
        if((flags&0x100fu)!=0x1007u || U32(d+80)!=4u ||
           !(U32(d+108)&0x1000u) || U32(d+112)!=0u || width<4u || height<4u ||
           ((flags&0x80000u) && U32(d+20)!=(width/4u)*(height/4u)*16u))
            return false;
        format=TextureFormat::DXT3;blockBytes=16;
    }
    else if(U32(d+84)==0 && U32(d+88)==32 &&
            U32(d+92)==0x00ff0000u && U32(d+96)==0x0000ff00u &&
            U32(d+100)==0x000000ffu && U32(d+104)==0xff000000u) {
        format=TextureFormat::ARGB32;
    } else if(visual && U32(d+84)==0 && U32(d+88)==32 && U32(d+96)==0xff00u) {
        // Some AC diffuse, glass and detail maps use RGBA rather than BGRA
        // byte order, or X instead of alpha. Only accept exact 8:8:8:8 masks,
        // tightly packed rows and explicit RGB/alpha flags. Never sample X.
        const auto flags=U32(d+8);
        redFirst=U32(d+92)==0xffu && U32(d+100)==0xff0000u;
        const bool blueFirst=U32(d+92)==0xff0000u && U32(d+100)==0xffu;
        noAlpha=U32(d+80)==0x40u && U32(d+104)==0;
        const bool alpha=U32(d+80)==0x41u && U32(d+104)==0xff000000u;
        if((!redFirst && !blueFirst) || (!alpha && !noAlpha) ||
           (flags&0x81007u)!=0x1007u || ((flags&8u) && U32(d+20)!=width*4u) ||
           !(U32(d+108)&0x1000u) || U32(d+112)!=0u)return false;
        format=TextureFormat::ARGB32;
    } else return false;
    std::size_t need=128;
    for(unsigned level=0;level<mip;++level) {
        const unsigned w=(width>>level)?(width>>level):1u;
        const unsigned h=(height>>level)?(height>>level):1u;
        const std::size_t rows=blockBytes ? ((h+3u)/4u? (h+3u)/4u:1u) : h;
        const std::size_t pitch=blockBytes ?
             std::size_t(((w+3u)/4u)?(w+3u)/4u:1u)*blockBytes : std::size_t(w)*4u;
        if(!Bounds(need,rows*pitch,size))return false;
        need+=rows*pitch;
    }
    // V1's experimental DDS contains 72 trailing padding bytes.
    // Do not accept padding in V2; unknown bytes could hide corrupt mip data.
    if((!legacy && need!=size) || (legacy && (size!=DdsSize || need!=128u+10936u ||
                                               width!=128 || height!=128 || mip!=8 ||
                                               format!=TextureFormat::DXT1)))
        return false;
    out.width=width;out.height=height;out.mips=mip;out.format=format;
    out.dds.assign(d,d+size);
    if(omitted)out.dds[28]=1;
    if(redFirst || noAlpha){
        // Normalize every checked mip in the retained buffer. No second
        // allocation, format change on the GPU or edit to the source image.
        auto& image=out.dds;
        if(redFirst)std::swap_ranges(image.begin()+92,image.begin()+96,image.begin()+100);
        if(noAlpha){image[80]=0x41;image[107]=0xff;}
        for(std::size_t i=128;i<need;i+=4){
            if(redFirst)std::swap(image[i],image[i+2]);
            if(noAlpha)image[i+3]=0xff;
        }
    }
    return true;
}
inline bool Parse(const std::uint8_t* d,std::size_t size,Model& out,std::string& error) {
    const auto fail=[&](const char* message){error=message;return false;};
    if(!d || size<36 || size>MaxSidecarBytes)return fail("sidecar file size");
    const bool legacy=std::memcmp(d,"OVRCAB15",8)==0;
    const bool v2=std::memcmp(d,"OVRCABH2",8)==0;
    const bool v3=std::memcmp(d,"OVRCABH3",8)==0;
    const bool v4=std::memcmp(d,"OVRCABH4",8)==0;
    if(!legacy && !v2 && !v3 && !v4)return fail("sidecar signature");
    const unsigned version=U32(d+8),groups=U32(d+12),materials=U32(d+16);
    const unsigned vertices=U32(d+20),triangles=U32(d+24);
    const unsigned expectedVersion=legacy?1u:(v2?2u:(v3?3u:4u));
    if(version!=expectedVersion || groups==0 || materials==0 ||
       groups>MaxGroups || materials>MaxMaterials ||
       vertices>MaxVertices || triangles>MaxTriangles ||
       (legacy && (groups!=Groups || materials!=Materials ||
                    vertices!=Vertices || triangles!=Triangles)) ||
       U32(d+28)!=size-36 || U32(d+32)!=Crc32(d+36,size-36))
        return fail("sidecar header/CRC");
    Model parsed;
    parsed.highQuality=!legacy;
    parsed.pbrEnabled=v3||v4;
    parsed.dashboardEnabled=v4;
    parsed.meshes.reserve(groups);
    std::size_t pos=36,bytesGpu=0;
    std::uint64_t nv=0,nt=0;
    for(unsigned g=0;g<groups;++g) {
        const unsigned headBytes=legacy?12u:16u;
        if(!Bounds(pos,headBytes,size))return fail("group header");
        const unsigned nameLen=U16(d+pos),mat=U16(d+pos+2);
        const unsigned n=U32(d+pos+4),ic=U32(d+pos+8);
        const unsigned indexWidth=legacy?2u:U32(d+pos+12);
        pos+=headBytes;
        if(nameLen==0 || nameLen>256 || mat>=materials ||
           n<3 || n>MaxVertices || ic<3 || ic%3!=0 ||
           ic>MaxTriangles*3u || (indexWidth!=2 && indexWidth!=4) ||
           (indexWidth==2 && n>65535u))
            return fail("group bounds");
        const std::size_t vb=std::size_t(n)*sizeof(Vertex);
        const std::size_t ib=std::size_t(ic)*indexWidth;
        if(!Bounds(pos,std::size_t(nameLen)+vb+ib,size))
            return fail("group data");
        if(bytesGpu+vb+ib>MaxGpuPayloadBytes)return fail("sidecar GPU budget");
        bytesGpu+=vb+ib;
        Mesh mesh;
        mesh.name.assign(reinterpret_cast<const char*>(d+pos),nameLen);
        if(mesh.name.empty() || mesh.name.find('\0')!=std::string::npos ||
           (legacy && mesh.name.compare(0,3,"LHD")!=0))
            return fail("group identity");
        mesh.material=mat;mesh.index32=indexWidth==4;
        pos+=nameLen;
        mesh.vertices.resize(n);
        std::memcpy(mesh.vertices.data(),d+pos,vb);
        pos+=vb;
        for(const auto& vertex:mesh.vertices){
            for(float f:{vertex.x,vertex.y,vertex.z,vertex.nx,vertex.ny,
                         vertex.nz,vertex.u,vertex.v})
                if(!std::isfinite(f)||std::fabs(f)>10000.f)
                    return fail("nonfinite vertex");
        }
        mesh.indices.resize(ic);
        for(unsigned i=0;i<ic;++i) {
            const unsigned idx=indexWidth==4?U32(d+pos+std::size_t(i)*4u):
                                               U16(d+pos+std::size_t(i)*2u);
            if(idx>=n)return fail("index outside vertex group");
            mesh.indices[i]=idx;
        }
        // A CRC-valid sidecar can still contain only zero-area triangles.
        // Such a mesh reports successful GPU submission but draws no car;
        // the native callback would then be suppressed in the same frame.
        // Allow degenerate helper triangles, but require at least one real
        // triangle in every group before admitting the external model.
        bool hasDrawableTriangle=false;
        for(unsigned i=0;i<ic;i+=3u) {
            const auto& a=mesh.vertices[mesh.indices[i]];
            const auto& b=mesh.vertices[mesh.indices[i+1u]];
            const auto& c=mesh.vertices[mesh.indices[i+2u]];
            const double ux=double(b.x)-a.x,uy=double(b.y)-a.y,uz=double(b.z)-a.z;
            const double vx=double(c.x)-a.x,vy=double(c.y)-a.y,vz=double(c.z)-a.z;
            if(uy*vz-uz*vy!=0.0 || uz*vx-ux*vz!=0.0 || ux*vy-uy*vx!=0.0) {
                hasDrawableTriangle=true;
                break;
            }
        }
        if(!hasDrawableTriangle)return fail("group degenerate geometry");
        pos+=ib;
        nv+=n;nt+=ic/3u;
        if(nv>vertices||nt>triangles)return fail("model total");
        parsed.meshes.push_back(std::move(mesh));
    }
    if(nv!=vertices || nt!=triangles)return fail("model total");
    parsed.textures.reserve(materials);
    for(unsigned i=0;i<materials;++i) {
        if(!Bounds(pos,4,size))return fail("dds length");
        const unsigned len=U32(d+pos);pos+=4;
        if(len<128 || !Bounds(pos,len,size) ||
           bytesGpu+len>MaxGpuPayloadBytes)return fail("dds bounds/budget");
        Texture texture;
        if(!ParseDds(d+pos,len,texture,legacy))return fail("unsupported dds texture");
        bytesGpu+=len;
        parsed.textures.push_back(std::move(texture));
        pos+=len;
    }
    if(v3 || v4) {
        constexpr char pbrMagic[]="OVCPBR3!";
        if(!Bounds(pos,8,size) || std::memcmp(d+pos,pbrMagic,8)!=0)
            return fail("pbr extension");
        pos+=8;
        parsed.pbrMaterials.reserve(materials);
        for(unsigned i=0;i<materials;++i) {
            if(!Bounds(pos,12,size))return fail("pbr material factors");
            PbrMaterial mat;
            mat.roughness=F32(d+pos);
            mat.metallic=F32(d+pos+4);
            mat.normalScale=F32(d+pos+8);
            pos+=12;
            if(!std::isfinite(mat.roughness) || mat.roughness<0.04f ||
               mat.roughness>1.0f || !std::isfinite(mat.metallic) ||
               mat.metallic<0.f || mat.metallic>1.f ||
               !std::isfinite(mat.normalScale) || mat.normalScale<0.f ||
               mat.normalScale>2.f)return fail("pbr factor bounds");
            for(Texture* map:{&mat.normal,&mat.orm}) {
                if(!Bounds(pos,4,size))return fail("pbr map length");
                const unsigned len=U32(d+pos);pos+=4;
                if(!len)continue;
                if(len<128 || !Bounds(pos,len,size) ||
                   bytesGpu+len>MaxGpuPayloadBytes)
                    return fail("pbr map bounds/budget");
                if(!ParseDds(d+pos,len,*map,false))
                    return fail("unsupported pbr dds texture");
                bytesGpu+=len;
                pos+=len;
            }
            parsed.pbrMaterials.push_back(std::move(mat));
        }
    }
    if(v4) {
        constexpr char dashMagic[]="OVCDASH4";
        if(!Bounds(pos,12,size) || std::memcmp(d+pos,dashMagic,8)!=0)
            return fail("dashboard extension");
        const unsigned bindings=U32(d+pos+8);
        pos+=12;
        if(bindings>MaxGroups)return fail("dashboard binding count");
        parsed.dashboardBindings.reserve(bindings);
        std::vector<bool> meshBound(groups,false);
        for(unsigned i=0;i<bindings;++i) {
            constexpr std::size_t RecordBytes=56;
            if(!Bounds(pos,RecordBytes,size))
                return fail("dashboard binding record");
            DashboardBinding b;
            b.meshIndex=U32(d+pos);
            b.kind=static_cast<DashboardKind>(U32(d+pos+4));
            b.gear=U32(d+pos+8);
            if(U32(d+pos+12)!=0u)return fail("dashboard reserved field");
            for(unsigned k=0;k<3;++k)b.pivot[k]=F32(d+pos+16+k*4u);
            for(unsigned k=0;k<3;++k)b.axis[k]=F32(d+pos+28+k*4u);
            b.inputMin=F32(d+pos+40);b.inputMax=F32(d+pos+44);
            b.angleMinRad=F32(d+pos+48);b.angleMaxRad=F32(d+pos+52);
            pos+=RecordBytes;
            if(b.kind==DashboardKind::SpeedDigitVisible || !ValidDashboardBinding(b,groups) || meshBound[b.meshIndex])
                return fail("dashboard binding bounds");
            meshBound[b.meshIndex]=true;
            parsed.dashboardBindings.push_back(b);
        }
    }
    if(pos!=size)return fail("trailing sidecar data");
    parsed.vertices=vertices;parsed.triangles=triangles;
    out=std::move(parsed);
    error.clear();
    return true;
}
// Portable failure policy: a failed x86 D3D9Ex allocation is retried only
// after device Reset or an actual different device. No per-frame OOM storm.
struct GpuRetryPolicy {
    std::uintptr_t rejectedDevice=0;
    bool CanAttempt(const void* device) const noexcept {
        return device &&
            reinterpret_cast<std::uintptr_t>(device)!=rejectedDevice;
    }
    void NoteFailure(const void* device) noexcept {
        rejectedDevice=reinterpret_cast<std::uintptr_t>(device);
    }
    void OnReset() noexcept {rejectedDevice=0;}
};
struct Gate {
    bool optIn=false,vr=false,seat=false,gameplay=false,stereo=false;
    bool playerDraw=false,deviceReady=false,stateRecording=false;
    unsigned char carKind=255;
    // Read-only guest player vehicle ID. Only the explicitly allowed retail
    // car IDs below may opt into the two additional experimental sidecars.
    bool allowOtherFerrari=false;
    unsigned char carId=255,expectedCarId=255;
};
constexpr bool IsF50RetailCarId(unsigned char carId) noexcept {
    return carId==2u || carId==17u;
}
static_assert(IsF50RetailCarId(2u) && IsF50RetailCarId(17u) &&
              !IsF50RetailCarId(0u) && !IsF50RetailCarId(15u),
              "F50 retail ID contract");
inline bool Eligible(const Gate& g) noexcept {
    const bool matchF50=!g.allowOtherFerrari&&
        IsF50RetailCarId(g.carId)&&g.carId==g.expectedCarId;
    // PC retail player-car IDs are bounded by the 30-row native seat/car
    // table. Every extra external model still uses a fixed per-ID filename,
    // verified player identity and the same fail-closed parser/GPU gates.
    const bool knownAdditionalId=g.carId<30u;
    const bool matchAdditional=g.allowOtherFerrari&&knownAdditionalId&&
        g.carId==g.expectedCarId;
    return g.optIn&&g.vr&&g.seat&&g.gameplay&&g.stereo&&g.playerDraw&&
           g.deviceReady&&!g.stateRecording&&(matchF50||matchAdditional);
}
} // namespace OutRunVR::DinoSidecar