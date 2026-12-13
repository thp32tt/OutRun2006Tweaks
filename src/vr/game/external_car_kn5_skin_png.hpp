#pragma once
// Narrow CPU-only PNG decoder for a KN5 skin. No code from car assets is run.
// Inflate and CRC use the project's existing vendored miniz library. Pixel filtering
// follows W3C PNG section 9; output is a single straight-alpha D3D9 ARGB level.
#include "dino_external_sidecar.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>
// Avoid exporting miniz's zlib macros into the renderer translation unit.
#ifndef MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#define OUTRUN_KN5_UNDEF_MINIZ_ALIAS_FLAG
#endif
#include "../../../external/miniz/miniz.h"
#ifdef OUTRUN_KN5_UNDEF_MINIZ_ALIAS_FLAG
#undef OUTRUN_KN5_UNDEF_MINIZ_ALIAS_FLAG
#undef MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#endif

namespace OutRunVR::DinoSidecar::Kn5Skin {
inline constexpr std::size_t MaxPictureBytes=Kn5MaxPictureBytes;
namespace PngDetail {
inline std::uint32_t Big(const std::uint8_t* d) noexcept {
    return (std::uint32_t(d[0])<<24)|(std::uint32_t(d[1])<<16)|(std::uint32_t(d[2])<<8)|d[3];
}
inline unsigned Paeth(int a,int b,int c) noexcept {
    const auto p=a+b-c,pa=std::abs(p-a),pb=std::abs(p-b),pc=std::abs(p-c);
    return static_cast<unsigned>(pa<=pb&&pa<=pc?a:pb<=pc?b:c);
}
} // namespace PngDetail

// Power-of-two 2D images within the existing DDS upload bounds. Noninterlaced
// 8-bit gray, RGB, palette, gray+alpha and RGBA only. Do not silently discard
// palette/color-key transparency, ignore critical chunks or accept APNG.
inline bool DecodePng(const std::uint8_t* p,std::size_t size,std::vector<std::uint8_t>& out) {
    using namespace PngDetail;
    out.clear();
    constexpr std::uint8_t signature[]{137,80,78,71,13,10,26,10};
    if(!p||size<45||size>MaxPictureBytes||std::memcmp(p,signature,8)!=0)return false;
    bool head=false,palette=false,trans=false,idat=false,closed=false,end=false;
    unsigned w=0,h=0,type=0,bpp=0,entries=0,chunks=0;
    std::array<std::array<std::uint8_t,4>,256> colors{};
    std::array<unsigned,3> key{};
    std::vector<std::uint8_t> z;
    std::size_t offset=8;
    while(offset<size) {
        if(size-offset<12||++chunks>4096)return false;
        const std::size_t n=Big(p+offset);
        if(n>size-offset-12)return false;
        const auto* name=p+offset+4;const auto* d=name+4;
        if(mz_crc32(0,name,n+4)!=Big(d+n))return false;
        for(unsigned i=0;i<4;++i)if(!(name[i]>='A'&&name[i]<='Z')&&!(name[i]>='a'&&name[i]<='z'))return false;
        if(name[2]&32u)return false;
        auto is=[&](const char* tag){return std::memcmp(name,tag,4)==0;};
        offset+=12+n;
        if(idat&&!is("IDAT"))closed=true;
        if(is("IHDR")) {
            if(head||chunks!=1||n!=13)return false;
            w=Big(d);h=Big(d+4);type=d[9];
            bpp=type==0||type==3?1:type==2?3:type==4?2:type==6?4:0;
            if(!bpp||!w||!h||w>Kn5MaxTextureEdge||h>Kn5MaxTextureEdge||(w&(w-1))||(h&(h-1))||
               d[8]!=8||d[10]||d[11]||d[12])return false;
            head=true;
        }else if(!head)return false;
        else if(is("PLTE")) {
            if(palette||trans||idat||type==0||type==4||!n||n%3||n>768)return false;
            entries=static_cast<unsigned>(n/3);
            for(unsigned i=0;i<entries;++i)colors[i]={d[i*3],d[i*3+1],d[i*3+2],255};
            palette=true;
        }else if(is("tRNS")) {
            if(trans||idat)return false;
            if(type==3) {
                if(!palette||!n||n>entries)return false;
                for(std::size_t i=0;i<n;++i)colors[i][3]=d[i];
            }else if(type==0||type==2) {
                const unsigned count=type==0?1:3;
                if(n!=2u*count)return false;
                for(unsigned i=0;i<count;++i){if(d[2*i])return false;key[i]=d[2*i+1];}
            }else return false;
            trans=true;
        }else if(is("IDAT")) {
            if(closed||(type==3&&!palette))return false;
            z.insert(z.end(),d,d+n);idat=true;
        }else if(is("IEND")) {
            if(!idat||n!=0||offset!=size)return false;
            end=true;break;
        }else if(!(name[0]&32u)||is("acTL")||is("fcTL")||is("fdAT"))return false;
    }
    if(!end||z.empty())return false;
    const auto row=std::size_t(w)*bpp;
    std::vector<std::uint8_t> raw((row+1)*h);
    mz_ulong written=static_cast<mz_ulong>(raw.size()),used=static_cast<mz_ulong>(z.size());
    if(mz_uncompress2(raw.data(),&written,z.data(),&used)!=MZ_OK||written!=raw.size()||used!=z.size())return false;
    std::vector<std::uint8_t>().swap(z);
    std::vector<std::uint8_t> dds(128+std::size_t(w)*h*4);
    std::memcpy(dds.data(),"DDS ",4);
    auto put=[&](unsigned off,unsigned v) {
        for(unsigned i=0;i<4;++i)dds[off+i]=static_cast<std::uint8_t>(v>>(8*i));
    };
    put(4,124);put(8,0x100fu);put(12,h);put(16,w);put(20,w*4);put(28,1);
    put(76,32);put(80,0x41u);put(88,32);put(92,0xff0000u);put(96,0xff00u);
    put(100,0xffu);put(104,0xff000000u);put(108,0x1000u);
    for(unsigned y=0;y<h;++y) {
        auto* q=raw.data()+std::size_t(y)*(row+1)+1;
        const auto filter=q[-1];if(filter>4)return false;
        const auto* prev=y?q-row-1:nullptr;
        for(std::size_t x=0;x<row;++x) {
            const unsigned a=x>=bpp?q[x-bpp]:0,b=prev?prev[x]:0,c=prev&&x>=bpp?prev[x-bpp]:0;
            const unsigned prediction=filter==1?a:filter==2?b:filter==3?(a+b)/2:filter==4?Paeth(a,b,c):0;
            q[x]=static_cast<std::uint8_t>(q[x]+prediction);
        }
        for(unsigned x=0;x<w;++x) {
            const auto* s=q+std::size_t(x)*bpp;
            auto* d=dds.data()+128+(std::size_t(y)*w+x)*4;
            if(type==3) {
                if(s[0]>=entries)return false;
                const auto& c=colors[s[0]];d[0]=c[2];d[1]=c[1];d[2]=c[0];d[3]=c[3];
            }else if(type==0||type==4) {
                d[0]=d[1]=d[2]=s[0];d[3]=type==4?s[1]:trans&&s[0]==key[0]?0:255;
            }else {
                d[0]=s[2];d[1]=s[1];d[2]=s[0];
                d[3]=type==6?s[3]:trans&&s[0]==key[0]&&s[1]==key[1]&&s[2]==key[2]?0:255;
            }
        }
    }
    out.swap(dds);
    return true;
}
} // namespace OutRunVR::DinoSidecar::Kn5Skin
