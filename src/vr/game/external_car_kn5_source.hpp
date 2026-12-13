#pragma once
// Experimental, process-local AC body source. All directory reads belong
// to the asynchronous CPU worker, never the player callback or either eye.
#include <algorithm>
#include <array>
#include <cwchar>
#include <filesystem>
#include <utility>
#include <string>
#include <string_view>
#include <system_error>
#include "external_car_selection.hpp"
#include "external_car_kn5.hpp"
#include "external_car_kn5_acd.hpp"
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

// Exactly one manager mapping per launch. Null means absent; a present but
// empty, malformed or oversized field cannot activate a different route.
enum class Kind { Ovc, F50Folder, Manager, Rejected };
struct Launch {
    Kind kind=Kind::Ovc;
    std::array<wchar_t,97> car{};
    std::array<wchar_t,97> skin{};
};
inline bool ManagedLeaf(std::wstring_view name) noexcept {
    if(name.empty()||name.size()>96u)return false;
    wchar_t lower[97]{};
    for(std::size_t i=0;i<name.size();++i){
        const auto c=name[i];
        if(c>=L'A'&&c<=L'Z')lower[i]=static_cast<wchar_t>(c+L'a'-L'A');
        else if((c>=L'a'&&c<=L'z')||(c>=L'0'&&c<=L'9')||c==L'_'||c==L'-')lower[i]=c;
        else return false;
    }
    const std::wstring_view s(lower,name.size());
    if(s==L"aux"||s==L"nul"||s==L"con"||s==L"prn"||s==L"collider")return false;
    return !(s.size()==4u&&(s.substr(0,3)==L"com"||s.substr(0,3)==L"lpt")&&
             s[3]>=L'0'&&s[3]<=L'9');
}
inline Launch Choose(const wchar_t* mode,const wchar_t* slot,const wchar_t* car,
                     bool generic,unsigned char id,const wchar_t* skin=nullptr) noexcept {
    const bool enabled=mode&&std::wstring_view(mode)==L"1";
    if(!slot&&!car){
        if(skin)return {Kind::Rejected,{}};
        if(mode&&!enabled&&std::wstring_view(mode)!=L"0")return {Kind::Rejected,{}};
        return {UseAssettoF50Kn5(enabled,true,generic,id)?Kind::F50Folder:Kind::Ovc,{}};
    }
    if(!enabled||!generic||!slot||!car||id>=30u||!ManagedLeaf(car))
        return {Kind::Rejected,{}};
    const std::wstring_view digits(slot);
    if(digits.empty()||digits.size()>2u||(digits.size()>1u&&digits.front()==L'0'))
        return {Kind::Rejected,{}};
    unsigned requested=0;
    for(const auto c:digits){
        if(c<L'0'||c>L'9')return {Kind::Rejected,{}};
        requested=requested*10u+static_cast<unsigned>(c-L'0');
    }
    if(!IsFerrari16CanonicalCarId(static_cast<unsigned char>(requested))||
       CanonicalFerrariExternalCarId(id)!=requested)return {Kind::Rejected,{}};
    Launch result{Kind::Manager,{}};
    std::copy_n(car,std::wcslen(car),result.car.begin());
    if(skin){
        // A supplied empty string denotes an invalid/oversized Windows env
        // read; the manager omits this variable for the embedded default.
        const std::wstring_view name(skin);
        if(name.empty()||name.size()>=result.skin.size())return {Kind::Rejected,{}};
        std::copy(name.begin(),name.end(),result.skin.begin());
    }
    return result;
}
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

// One verified handle per active load. FILE_SHARE_READ prevents writers,
// replacement and truncation across the parser's independent range reads.
class BodyFile final {
    HANDLE file_=INVALID_HANDLE_VALUE;
    std::uint64_t length_=0;
    static bool ReadAt(void* context,std::uint64_t pos,std::uint8_t* out,
                       std::size_t count) noexcept {
        const auto& self=*static_cast<const BodyFile*>(context);
        if(pos>self.length_ || count>self.length_-pos)return false;
        LARGE_INTEGER offset{};
        offset.QuadPart=static_cast<LONGLONG>(pos);
        if(!SetFilePointerEx(self.file_,offset,nullptr,FILE_BEGIN))return false;
        while(count){
            const auto step=static_cast<DWORD>((std::min)(count,std::size_t{1024u*1024u}));
            DWORD got=0;
            if(!::ReadFile(self.file_,out,step,&got,nullptr) || got!=step)return false;
            count-=step;
            out+=step;
        }
        return true;
    }
public:
    BodyFile()=default;
    BodyFile(const BodyFile&)=delete;
    BodyFile& operator=(const BodyFile&)=delete;
    ~BodyFile() noexcept {if(file_!=INVALID_HANDLE_VALUE)CloseHandle(file_);}
    bool Open(const fs::path& p) noexcept {
        if(file_!=INVALID_HANDLE_VALUE)return false;
        file_=CreateFileW(p.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,
                          OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        LARGE_INTEGER bytes{};
        if(file_==INVALID_HANDLE_VALUE || !OpenedExpectedFile(file_,p.c_str()) ||
           !GetFileSizeEx(file_,&bytes) || bytes.QuadPart<36)return false;
        length_=static_cast<std::uint64_t>(bytes.QuadPart);
        return true;
    }
    Kn5Detail::Input Source() noexcept {return {length_,this,&ReadAt};}
};
#endif
inline bool SingleFile(const fs::path& p) {
    return Ordinary(p,false)&&fs::hard_link_count(p)==1u;
}
inline std::string ReferenceKey(const std::string& name,const char* ext) {
    // A model/curve reference is an ASCII leaf, never an absolute, parent,
    // stream, device or config-controlled path. Preserve spelling on disk.
    if(name.empty()||name.size()>240u)return {};
    for(const unsigned char c:name)if(c<0x20u||c>0x7eu)return {};
    auto folded=Fold(std::wstring(name.begin(),name.end()));
    if(!SafeLeaf(folded)||folded==L"collider.kn5"||fs::path(folded).extension()!=ext)return {};
    return std::string(folded.begin(),folded.end());
}
} // namespace Kn5Source

// All reads (including INI, LUT and ACD) share the same handle-bound local
// file check. Never merge the car's loose config with any stale packed copy.
template<class Read>
inline bool ResolveAssettoKn5(const std::filesystem::path& game,
                               std::filesystem::path& out,Kn5DataFiles& files,
                               std::string& error,Read read,const Kn5Source::Launch& launch) {
    namespace fs=std::filesystem;
    using namespace Kn5Source;
    out.clear();files.clear();
    auto fail=[&](const char* why){error=why;return false;};
    try {
        if(!game.is_absolute()||!Ordinary(game,true))return fail("KN5_GAME_ROOT_INVALID");
        auto root=game;
        for(const auto* part:{"ExternalCars","AssettoCorsa"}){
            root/=part;
            if(!Ordinary(root,true))return fail("KN5_SOURCE_DIRECTORY_INVALID");
        }
        fs::path car;
        if(launch.kind==Kind::Manager){
            // Do not scan Cars or even inspect unrelated mod folders.
            const auto cars=root/"Cars";
            if(launch.car.back()!=0||!ManagedLeaf(launch.car.data())||!Ordinary(cars,true))
                return fail("KN5_MANAGER_LIBRARY_INVALID");
            car=cars/launch.car.data();
            if(!Ordinary(car,true))return fail("KN5_MANAGER_CAR_MISSING_OR_UNSAFE");
        }else if(launch.kind==Kind::F50Folder){
            root/="F50";
            if(!Ordinary(root,true))return fail("KN5_SOURCE_DIRECTORY_INVALID");
            unsigned count=0;
            for(const auto& entry:fs::directory_iterator(root)){
                if(++count>128u)return fail("KN5_TOO_MANY_ENTRIES");
                const auto& p=entry.path();
                const bool folder=fs::is_directory(entry.symlink_status());
                if(!Ordinary(p,folder))return fail("KN5_UNSAFE_ENTRY");
                const auto name=Fold(p.filename().wstring());
                if(!folder){
                    if(Fold(p.extension().wstring())==L".kn5"&&name!=L"collider.kn5")
                        return fail("KN5_EXPECT_CAR_FOLDER");
                    continue;
                }
                if(!SafeLeaf(name)||name==L"collider")return fail("KN5_UNSAFE_NAME");
                if(!car.empty())return fail("KN5_AMBIGUOUS_SOURCE");
                car=p;
            }
            if(car.empty())return fail("KN5_EXPECT_CAR_FOLDER");
        }else return fail("KN5_MANAGER_SELECTION_INVALID");
        const auto data=car/"data";
        const bool packed=fs::symlink_status(data).type()==fs::file_type::not_found;
        Kn5DataFiles config;
        auto loose=[&](const std::string& name,const std::string& key,std::size_t limit){
            const auto p=data/name;
            std::vector<std::uint8_t> bytes;
            if(!SingleFile(p)||!read(p,limit,bytes)||bytes.size()>limit)return false;
            if(bytes.empty()&&key!="digital_instruments.ini"&&key!="lods.ini")return false;
            config.emplace(key,std::string(bytes.begin(),bytes.end()));
            return true;
        };
        if(packed){
            const auto archive=car/"data.acd";
            const auto wide=car.filename().wstring();
            for(const wchar_t c:wide)if(c<L' '||c>L'~')return fail("KN5_ACD_FOLDER");
            std::vector<std::uint8_t> bytes;
            if(!SingleFile(archive)||!read(archive,Kn5AcdMaxBytes,bytes))
                return fail("KN5_ACD_MISSING_OR_UNSAFE");
            if(!ReadKn5Acd(bytes.data(),bytes.size(),std::string(wide.begin(),wide.end()),config,error))
                return false;
        }else{
            if(!Ordinary(data,true))return fail("KN5_GAUGE_DATA_UNSAFE");
            if(!loose("analog_instruments.ini","analog_instruments.ini",65536u))
                return fail("KN5_GAUGE_ANALOG_MISSING_OR_UNSAFE");
            for(const auto* file:{"digital_instruments.ini","lods.ini"}){
                if(fs::symlink_status(data/file).type()==fs::file_type::not_found)continue;
                if(!loose(file,file,65536u))return fail("KN5_GAUGE_INI_UNSAFE");
            }
        }
        // Some AC cars ship empty placeholders. Treat only blank optional
        // files as absent; a malformed LOD entry cannot select a fallback.
        for(const auto* key:{"digital_instruments.ini","lods.ini"}){
            const auto it=config.find(key);
            if(it==config.end())continue;
            std::string_view text=it->second;
            if(text.substr(0,3)=="\xef\xbb\xbf")text.remove_prefix(3);
            if(text.find_first_not_of(" \t\r\n")==std::string_view::npos)config.erase(it);
        }
        auto selected=car/car.filename();selected+=".kn5";
        const auto lod=config.find("lods.ini");
        if(lod!=config.end()){
            std::string name;
            if(!Kn5LodZeroName(lod->second,name,error))return false;
            if(ReferenceKey(name,".kn5").empty())return fail("KN5_LOD_UNSAFE_FILE");
            selected=car/name; // A present but invalid LOD_0 never falls back.
        }
        if(!SingleFile(selected))return fail("KN5_MAIN_FILE_MISSING");
        std::vector<std::string> luts;
        if(!Kn5GaugeLutNames(config.at("analog_instruments.ini"),luts,error))return false;
        if(luts.size()>2u)return fail("KN5_GAUGE_LUT_LIMIT");
        for(const auto& name:luts){
            const auto key=ReferenceKey(name,".lut");
            if(key.empty())return fail("KN5_GAUGE_LUT_UNSAFE");
            if(config.count(key))continue;
            if(packed||!loose(name,key,16384u))return fail("KN5_GAUGE_LUT_MISSING_OR_UNSAFE");
        }
        out=std::move(selected);
        files=std::move(config);
        error.clear();
        return true;
    }catch(const fs::filesystem_error&){
        return fail("KN5_SOURCE_IO_ERROR");
    }
}
} // namespace OutRunVR::DinoSidecar
