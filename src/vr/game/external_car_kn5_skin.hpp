#pragma once
// Worker-only skin lookup. Reference: rhythmerc/open-ac, src/app/car_files.cpp,
// skin_pictures, 526d966f6f3d8f7ce745ed00fa46cf03583bc173 (filename semantics;
// independent implementation). Do not enumerate/read skins on the render thread.
#include "external_car_kn5_source.hpp"
#include "external_car_kn5_skin_png.hpp"
#include <map>

namespace OutRunVR::DinoSidecar::Kn5Skin {
namespace fs=std::filesystem;
using Bytes=std::vector<std::uint8_t>;
enum class Result { Missing,Found,Rejected };
struct Index {
    fs::path car,selected;
    // Preserve path as enumerated. An empty path is a folded-name collision.
    std::map<std::string,fs::path> files;
};
inline char Lower(unsigned c) noexcept {
    return static_cast<char>(c>='A'&&c<='Z'?c+('a'-'A'):c);
}
inline bool SkinLeaf(std::wstring_view s) {
    if(s.empty()||s.size()>96||s.front()==L' '||s.front()==L'.'||
       s.back()==L' '||s.back()==L'.')return false;
    for(auto c:s)if(!(c>=L'A'&&c<=L'Z')&&!(c>=L'a'&&c<=L'z')&&!(c>=L'0'&&c<=L'9')&&
       c!=L' '&&c!=L'.'&&c!=L'_'&&c!=L'-')return false;
    return Kn5Source::SafeLeaf(Kn5Source::Fold(std::wstring(s)));
}
inline std::string Key(std::string_view s) {
    if(s.size()<5||s.size()>240)return {};
    std::string key;key.reserve(s.size());
    for(unsigned char c:s){if(c<32||c>126)return {};key.push_back(Lower(c));}
    const auto ext=key.substr(key.size()-4);
    if((ext!=".dds"&&ext!=".png")||
       !Kn5Source::SafeLeaf(std::wstring(key.begin(),key.end())))return {};
    return key;
}
inline std::string AsciiFilename(const fs::path& p) {
    // Never use locale-dependent wstring conversion while visiting unrelated skins.
    const auto s=p.filename().u8string();
    std::string key;key.reserve(s.size());
    for(auto c:s){const auto u=static_cast<unsigned char>(c);if(u>127)return {};key.push_back(Lower(u));}
    return key;
}
// No explicit selection => no folder probing and no accidental first-skin choice.
// A missing/unsafe explicit selection is a diagnostic, not a silent success.
inline bool Open(const fs::path& car,std::wstring_view skin,Index& out,std::string& error) {
    out={};error.clear();
    if(skin.empty())return true;
    auto fail=[&](const char* reason){error=reason;return false;};
    try {
        if(!SkinLeaf(skin))return fail("KN5_SKIN_NAME_INVALID");
        const auto skins=car/"skins";
        if(!car.is_absolute()||!Kn5Source::Ordinary(car,true)||!Kn5Source::Ordinary(skins,true))
            return fail("KN5_SKINS_DIRECTORY_INVALID");
        const auto folded=Kn5Source::Fold(std::wstring(skin));
        const std::string wanted(folded.begin(),folded.end());
        Index staged;staged.car=car;
        unsigned count=0;
        for(const auto& child:fs::directory_iterator(skins)) {
            if(++count>1024)return fail("KN5_SKIN_DIRECTORY_LIMIT");
            if(AsciiFilename(child.path())!=wanted)continue;
            if(!staged.selected.empty())return fail("KN5_SKIN_AMBIGUOUS");
            staged.selected=child.path();
        }
        if(staged.selected.empty()||!Kn5Source::Ordinary(staged.selected,true))
            return fail("KN5_SKIN_MISSING_OR_UNSAFE");
        count=0;
        for(const auto& entry:fs::directory_iterator(staged.selected)) {
            if(++count>1024)return fail("KN5_SKIN_ENTRY_LIMIT");
            const auto key=Key(AsciiFilename(entry.path()));
            if(key.empty())continue; // ui_skin.json, preview, configs, unrelated files
            const auto pair=staged.files.emplace(key,entry.path());
            if(!pair.second)pair.first->second.clear();
        }
        out=std::move(staged);
        return true;
    }catch(const fs::filesystem_error&){return fail("KN5_SKIN_DIRECTORY_IO");}
}
// Exact complete basename including extension; never turn a KN5 identifier into
// a path. Only the files the parser requests are opened. Missing uses embedded
// KN5 data; a selected invalid override is not silently reported as working.
// DDS payload validation/zero-mip normalization remain the parser's job (also
// accepts its special glass A8L8). The read callback must check the opened handle.
template<class Read,class Png>
inline Result ReadOverride(const Index& index,std::string_view ref,Read&& read,Bytes& out,
                           std::string& error,Png&& png) {
    out.clear();error.clear();
    if(index.selected.empty())return Result::Missing;
    const auto key=Key(ref);
    const auto found=index.files.find(key);
    if(key.empty()||found==index.files.end())return Result::Missing;
    auto fail=[&](const char* reason){error=reason;return Result::Rejected;};
    const auto& path=found->second;
    if(path.empty())return fail("KN5_SKIN_TEXTURE_AMBIGUOUS");
    try {
        if(!Kn5Source::Ordinary(index.car,true)||!Kn5Source::Ordinary(index.selected.parent_path(),true)||
           !Kn5Source::Ordinary(index.selected,true)||!Kn5Source::SingleFile(path))
            return fail("KN5_SKIN_TEXTURE_UNSAFE");
        Bytes file;
        if(!read(path,MaxPictureBytes,file)||file.size()>MaxPictureBytes)
            return fail("KN5_SKIN_TEXTURE_READ");
        if(key.compare(key.size()-4,4,".png")==0) {
            Bytes dds;
            if(!png(file.data(),file.size(),dds))return fail("KN5_SKIN_PNG_UNSUPPORTED");
            out.swap(dds);
        }else {
            if(file.size()<128||std::memcmp(file.data(),"DDS ",4)!=0||U32(file.data()+4)!=124||
               U32(file.data()+76)!=32)return fail("KN5_SKIN_DDS_INVALID");
            out.swap(file);
        }
        return Result::Found;
    }catch(const fs::filesystem_error&){return fail("KN5_SKIN_TEXTURE_IO");}
}
template<class Read>
inline Result ReadOverride(const Index& index,std::string_view ref,Read&& read,Bytes& out,std::string& error) {
    return ReadOverride(index,ref,std::forward<Read>(read),out,error,DecodePng);
}
} // namespace OutRunVR::DinoSidecar::Kn5Skin
