#pragma once
// Experimental, process-local F50 body source. All directory reads belong
// to the asynchronous CPU worker, never the player callback or either eye.
#include <cwchar>
#include <filesystem>
#include <utility>
#include <string>
#include <system_error>
#include "external_car_selection.hpp"
#ifdef _WIN32
#include <windows.h>
#endif

namespace OutRunVR::DinoSidecar {
constexpr bool UseAssettoF50Kn5(bool enabled,bool vehicle,bool generic,
                               unsigned char id) noexcept {
    return enabled && vehicle && generic && CanonicalFerrariExternalCarId(id)==2u;
}

namespace Kn5Source {
namespace fs=std::filesystem;
inline std::wstring Fold(std::wstring name) {
    for(auto& c:name)if(c>=L'A' && c<=L'Z')c+=L'a'-L'A';
    return name;
}
inline bool SafeLeaf(const std::wstring& folded) {
    if(folded.empty()||folded.front()==L'.'||folded.back()==L'.'||
       folded.back()==L' '||folded.find_first_of(L"\\/:*?\"<>|")!=std::wstring::npos)
        return false;
    for(const auto c:folded)if(c<L' ')return false;
    const auto stem=folded.substr(0,folded.find(L'.'));
    if(stem.empty()||stem.back()==L' '||stem==L"nul"||stem==L"con"||
       stem==L"aux"||stem==L"prn"||stem==L"conin$"||stem==L"conout$")return false;
    return !(stem.size()==4u && (stem.compare(0,3,L"com")==0||
             stem.compare(0,3,L"lpt")==0) &&
             std::wstring(L"0123456789\u00b9\u00b2\u00b3").find(stem[3])!=std::wstring::npos);
}
inline bool Ordinary(const fs::path& p,bool directory) {
    if(p.native().size()>=260u)return false;
#ifdef _WIN32
    // std::filesystem::is_symlink alone can miss NTFS junctions.
    const auto attr=GetFileAttributesW(p.c_str());
    if(attr==INVALID_FILE_ATTRIBUTES||(attr&FILE_ATTRIBUTE_REPARSE_POINT))return false;
#endif
    const auto status=fs::symlink_status(p);
    return directory?fs::is_directory(status):fs::is_regular_file(status);
}
#ifdef _WIN32
// Check the actual handle too: don't consume a substituted junction target,
// device, reparse point or hard link. This test profile uses a local game copy.
inline bool OpenedExpectedFile(HANDLE file,const wchar_t* expected) noexcept {
    BY_HANDLE_FILE_INFORMATION info{};
    if(GetFileType(file)!=FILE_TYPE_DISK||!GetFileInformationByHandle(file,&info)||
       (info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))||
       info.nNumberOfLinks!=1u)return false;
    wchar_t actual[MAX_PATH+4]{};
    const auto n=GetFinalPathNameByHandleW(file,actual,MAX_PATH+4,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
    return n>4u && n<MAX_PATH+4u && std::wcsncmp(actual,L"\\\\?\\",4u)==0 &&
        CompareStringOrdinal(actual+4,-1,expected,-1,TRUE)==CSTR_EQUAL;
}
#endif
} // namespace Kn5Source

inline bool ResolveAssettoF50Kn5(const std::filesystem::path& game,
                                  std::filesystem::path& out,std::string& error) {
    namespace fs=std::filesystem;
    using namespace Kn5Source;
    out.clear();
    auto fail=[&](const char* why){error=why;return false;};
    try {
        if(!game.is_absolute()||!Ordinary(game,true))return fail("KN5_GAME_ROOT_INVALID");
        auto root=game;
        for(const auto* part:{"ExternalCars","AssettoCorsa","F50"}){
            root/=part;
            if(!Ordinary(root,true))return fail("KN5_SOURCE_DIRECTORY_INVALID");
        }
        fs::path selected;
        unsigned count=0;
        for(const auto& entry:fs::directory_iterator(root)){
            if(++count>128u)return fail("KN5_TOO_MANY_ENTRIES");
            const auto& p=entry.path();
            const bool folder=fs::is_directory(entry.symlink_status());
            if(!Ordinary(p,folder))return fail("KN5_UNSAFE_ENTRY");
            const auto name=Fold(p.filename().wstring());
            if(!folder && (Fold(p.extension().wstring())!=L".kn5" ||
                           name==L"collider.kn5"))continue;
            if(!SafeLeaf(name)||(folder&&name==L"collider"))return fail("KN5_UNSAFE_NAME");
            if(!selected.empty())return fail("KN5_AMBIGUOUS_SOURCE");
            // An untouched AC car directory can contain many LODs, skins
            // and collider.kn5. Only the exact namesake model is allowed.
            selected=p;
            if(folder){
                selected/=p.filename();
                selected+=".kn5";
            }
        }
        if(selected.empty()||!Ordinary(selected,false))return fail("KN5_MAIN_FILE_MISSING");
        if(fs::hard_link_count(selected)!=1u)return fail("KN5_UNSAFE_ENTRY");
        out=std::move(selected);
        error.clear();
        return true;
    }catch(const fs::filesystem_error&){
        return fail("KN5_SOURCE_IO_ERROR");
    }
}
} // namespace OutRunVR::DinoSidecar
