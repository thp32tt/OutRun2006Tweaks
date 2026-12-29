#pragma once
#include <array>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <system_error>
namespace KoDesktop {
enum class FormatKind { Literal, Integer, AsciiText, Reject };
// A single plain x86 %d or %s. No widths, flags, positional/multiple
// conversions, length modifiers, %n, escaped percent or printf at all.
inline FormatKind formatKind(std::string_view text) noexcept {
    FormatKind kind=FormatKind::Literal;
    for(size_t i=0;i<text.size();++i) if(text[i]=='%'){
        if(kind!=FormatKind::Literal || ++i>=text.size()) return FormatKind::Reject;
        kind=text[i]=='d'?FormatKind::Integer:text[i]=='s'?FormatKind::AsciiText:FormatKind::Reject;
        if(kind==FormatKind::Reject)return kind;
    }
    return kind;
}
inline bool plainAscii(std::string_view value) noexcept {
    if(value.empty()||value.size()>96)return false;
    for(unsigned char ch:value)if(ch<32||ch>=127||ch=='%')return false;
    return true;
}
inline bool integerArg(int32_t value,std::array<char,16>& out) noexcept {
    auto r=std::to_chars(out.data(),out.data()+out.size()-1,value,10);
    if(r.ec!=std::errc{})return false;
    *r.ptr=0;return true;
}
template<size_t N> inline bool compose(std::string_view fmt,FormatKind kind,std::string_view arg,std::array<char,N>& out) noexcept{
    if(kind==FormatKind::Literal||kind==FormatKind::Reject||formatKind(fmt)!=kind||!plainAscii(arg))return false;
    if(kind==FormatKind::Integer){
        int32_t check{};auto r=std::from_chars(arg.data(),arg.data()+arg.size(),check,10);
        if(r.ec!=std::errc{}||r.ptr!=arg.data()+arg.size())return false;
    }
    size_t n=0;
    for(size_t i=0;i<fmt.size();++i){
        if(fmt[i]=='%'){
            ++i;
            if(arg.size()>N-1-n)return false;
            std::memcpy(out.data()+n,arg.data(),arg.size());n+=arg.size();
        }else{
            if(n>=N-1)return false;
            out[n++]=fmt[i];
        }
    }
    out[n]=0;return n>0;
}
}
