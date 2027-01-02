#pragma once
#include <array>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <system_error>

// Only the mod-owned ShowOutRunMilesOnMenu producer enters this scope.
// The printer sees the normal native printf and its original guest arguments;
// the opt-in Korean renderers may replace just its draw, never the producer's
// sign-in status, miles value, save data or account names.
namespace KoMenuStatus {
inline constexpr unsigned statusId=1140,milesId=541;
inline constexpr char format[]="%s - %s %d";
struct Invocation {const char* status;const char* miles;std::uint32_t count;};
inline thread_local const Invocation* active=nullptr;
struct Scope {
    Invocation value;
    const Invocation* previous;
    Scope(const char* s,const char* m,int count) noexcept
        :value{s,m,static_cast<std::uint32_t>(count)},previous(active){active=&value;}
    ~Scope(){active=previous;}
    Scope(const Scope&)=delete;
    Scope& operator=(const Scope&)=delete;
};
template<class Printer> inline void print(Printer fn,const char* s,const char* m,int count) {
    Scope owned(s,m,count);
    fn(format,s,m,count);
}
inline bool address(std::uintptr_t ptr) noexcept {
    return ptr==reinterpret_cast<std::uintptr_t>(format);
}
inline bool frontend(int mode) noexcept {
    return mode==4||mode==9||mode==0x0a||mode==0x20;
}
inline bool owns(const char*const* table,std::uint32_t status,std::uint32_t miles,std::uint32_t count) noexcept {
    return active&&table&&table[statusId]&&table[milesId]&&table[statusId]!=table[milesId]&&
        active->status==table[statusId]&&active->miles==table[milesId]&&
        reinterpret_cast<std::uintptr_t>(active->status)==status&&
        reinterpret_cast<std::uintptr_t>(active->miles)==miles&&
        active->count==count;
}
inline bool plain(std::string_view s) noexcept {
    if(s.empty()||s.size()>96)return false;
    for(unsigned char c:s)if(c<32||c>=127||c=='%')return false;
    return true;
}
template<std::size_t N,std::size_t K>
inline bool compose(std::string_view s,std::string_view m,std::uint32_t raw,
                    std::array<char,N>& original,std::array<char,K>& localized) noexcept {
    if(!plain(s)||!plain(m))return false;
    std::int32_t miles{};std::memcpy(&miles,&raw,sizeof miles);
    std::array<char,16> number{};
    auto cv=std::to_chars(number.data(),number.data()+number.size()-1,miles);
    if(cv.ec!=std::errc{})return false;
    const std::string_view digits(number.data(),cv.ptr-number.data());
    auto join=[](auto& out,const auto& parts){
        std::size_t pos=0;
        for(const auto part:parts){
            if(part.size()>out.size()-1-pos)return false;
            std::memcpy(out.data()+pos,part.data(),part.size());pos+=part.size();
        }
        out[pos]=0;return true;
    };
    return join(original,std::array<std::string_view,5>{s," - ",m," ",digits})&&
           join(localized,std::array<std::string_view,2>{"로그인되지 않음 - 아웃런 마일: ",digits});
}
}
