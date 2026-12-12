#pragma once
// Standard AC data.acd instrument container, in-memory only (no extraction).
// Byte layout and folder-name arithmetic adapted from rhythmerc/open-ac,
// src/openac/formats/ac/acd.cpp, MIT. Full notice in THIRD_PARTY_NOTICES.md.
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace OutRunVR::DinoSidecar {
inline constexpr std::size_t Kn5AcdMaxBytes=16u*1024u*1024u;

namespace Kn5AcdDetail {
inline char Lower(char c) noexcept { return c>='A'&&c<='Z'?static_cast<char>(c-'A'+'a'):c; }
inline bool NameChar(char c) noexcept {
    return (c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'||c=='-';
}
inline std::string Key(std::string_view folder) {
    if(folder.empty()||folder.size()>96u)return {};
    std::string name;
    name.reserve(folder.size());
    for(char c:folder){
        c=Lower(c);
        if(!NameChar(c))return {};
        name+=c;
    }
    const auto n=name.size();
    const auto at=[&](std::size_t i){return std::int64_t(static_cast<unsigned char>(name[i]));};
    std::array<std::uint64_t,8> k{{0,0,0,131,66,101,0,0}};
    for(std::size_t i=0;i<n;++i)k[0]+=std::uint64_t(at(i));
    for(std::size_t i=0;i+1u<n;i+=2u)k[1]=k[1]*std::uint64_t(at(i))-std::uint64_t(at(i+1u));
    std::int64_t third=0; // ASCII car-id + length limits keep intermediates below 2^63.
    for(std::size_t i=1;i+3u<n;i+=3u)third=third*at(i)/(at(i+1u)+27)-(27+at(i-1u));
    k[2]=std::uint64_t(third);
    for(std::size_t i=1;i<n;++i)k[3]-=std::uint64_t(at(i));
    for(std::size_t i=1;i+4u<n;i+=4u)k[4]=k[4]*std::uint64_t(at(i)+15)*std::uint64_t(at(i-1u)+15)+22u;
    std::int64_t seventh=171,eighth=171;
    for(std::size_t i=0;i+2u<n;i+=2u){k[5]-=std::uint64_t(at(i));seventh%=at(i);}
    for(std::size_t i=0;i+1u<n;++i)eighth=eighth/at(i)+at(i+1u);
    k[6]=std::uint64_t(seventh);k[7]=std::uint64_t(eighth);
    std::string key;
    for(std::size_t i=0;i<k.size();++i)key+=(i?"-":"")+std::to_string(k[i]&255u);
    return key;
}
inline bool PlainText(std::string_view s) noexcept {
    for(unsigned char c:s)
        if(c==127u||(c<32u&&c!=9u&&c!=10u&&c!=13u))return false;
    return true;
}
} // namespace Kn5AcdDetail

inline bool ReadKn5Acd(const std::uint8_t* data,std::size_t size,std::string_view folder,
                       std::map<std::string,std::string>& output,std::string& failure) {
    using namespace Kn5AcdDetail;
    const auto fail=[&](const char* why){failure=why;return false;};
    if(!data||size<8u||size>Kn5AcdMaxBytes)return fail("KN5_ACD_SIZE");
    const auto key=Key(folder);
    if(key.empty())return fail("KN5_ACD_FOLDER");
    std::size_t off=0,decoded=0;
    const auto word=[&](){
        const auto* p=data+off;off+=4u;
        return std::uint32_t(p[0])|(std::uint32_t(p[1])<<8u)|(std::uint32_t(p[2])<<16u)|
            (std::uint32_t(p[3])<<24u);
    };
    if(word()==static_cast<std::uint32_t>(-1111))off=8u;else off=0u;
    std::map<std::string,std::string> files;
    for(unsigned count=0;off<size;++count){
        if(count>=512u||size-off<4u)return fail("KN5_ACD_RECORD");
        const auto n=word();
        if(!n||n>192u||n>size-off||size-off-n<4u)return fail("KN5_ACD_RECORD");
        std::string leaf;
        leaf.reserve(n);
        for(auto end=off+n;off<end;++off)leaf+=Lower(static_cast<char>(data[off]));
        const auto length=word();
        if(length>(size-off)/4u)return fail("KN5_ACD_RECORD");
        const bool instrument=leaf=="analog_instruments.ini"||
            leaf=="digital_instruments.ini"||leaf=="lods.ini";
        bool lut=leaf.size()>4u&&leaf.compare(leaf.size()-4u,4u,".lut")==0;
        if(lut)for(auto i=0u;i<leaf.size()-4u;++i)
            if(!NameChar(leaf[i])&&leaf[i]!=' '&&leaf[i]!='.'&&leaf[i]!='('&&leaf[i]!=')')lut=false;
        if(lut&&(leaf.front()=='.'||leaf.front()==' '))lut=false;
        if(instrument&&(length>65536u||(!length&&leaf=="analog_instruments.ini")))
            return fail("KN5_ACD_MEMBER_SIZE");
        if(length&&(instrument||(lut&&length<=16384u))){
            if(files.size()>=128u||length>1024u*1024u-decoded)return fail("KN5_ACD_MEMBER_SIZE");
            std::string text(length,'\0');
            for(std::size_t i=0;i<length;++i)
                text[i]=static_cast<char>(static_cast<std::uint8_t>(data[off+4u*i]-
                    static_cast<std::uint8_t>(key[i%key.size()])));
            const bool plain=PlainText(text);
            auto view=std::string_view(text);
            if(view.substr(0,3)=="\xef\xbb\xbf")view.remove_prefix(3u);
            const bool ignoredOptional=instrument&&leaf!="analog_instruments.ini"&&
                view.find_first_not_of(" \t\r\n")==std::string_view::npos;
            if(instrument&&!ignoredOptional&&(!plain||text.find('[')==std::string::npos))
                return fail("KN5_ACD_MEMBER_TEXT");
            // Binary or unrelated LUT records are not executable inputs. If
            // a required dial names one, calibration validation rejects it.
            if(plain&&!ignoredOptional){
                if(!files.emplace(std::move(leaf),std::move(text)).second)return fail("KN5_ACD_DUPLICATE");
                decoded+=length;
            }
        }
        off+=std::size_t(length)*4u;
    }
    if(files.find("analog_instruments.ini")==files.end())return fail("KN5_ACD_NO_ANALOG");
    output=std::move(files);
    failure.clear();
    return true;
}
} // namespace OutRunVR::DinoSidecar
