#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace OutRunVR::AcDebug::Policy {
// Separate finite channels: noisy stage transitions cannot exhaust the budget
// for a device loss or a later parser failure. No frame/pose IDs in the key.
struct Budget {
    static constexpr unsigned Burst=8, Limit=160;
    struct Stamp { std::uint64_t signature=0,when=0; };
    Stamp recent[32]{};
    unsigned written=0,burst=0;
    std::uint64_t window=0;
    bool Admit(std::uint64_t signature,std::uint64_t now) noexcept {
        if(written>=Limit)return false;
        if(now-window>=1000){window=now;burst=0;}
        if(burst>=Burst)return false;
        for(const auto& stamp:recent)
            if(signature && stamp.signature==signature && now-stamp.when<10000)return false;
        recent[written%32]={signature,now};
        ++written;
        ++burst;
        return true;
    }
};

constexpr bool Safe(unsigned c) noexcept {
    return (c>='a'&&c<='z') || (c>='A'&&c<='Z') || (c>='0'&&c<='9') || c=='_' || c=='-';
}
// Managed car/skin fields are single leaves, not paths. Reject rather than
// echo any part of a malformed request. Never record a command line.
// Skin folders alone permit internal spaces and dots. '+' is not a valid
// skin input, so use it for spaces to preserve the 96-byte single-token field.
inline const char* Leaf(char (&out)[97],const wchar_t* input,bool skin=false) noexcept {
    if(!input||!*input)return "NONE";
    std::size_t n=0;
    while(input[n]){
        if(n==96)return "INVALID";
        const auto c=input[n];
        const bool separator=skin && n>0 && (c==L' '||c==L'.') && input[n+1]!=0;
        if(!separator && !Safe(static_cast<unsigned>(c)))return "INVALID";
        out[n]=c==L' '?'+':static_cast<char>(c);
        ++n;
    }
    out[n]=0;
    return out;
}
inline const char* Token(char (&out)[97],const char* input) noexcept {
    if(!input||!*input)return "NONE";
    // These parser rejections append an untrusted texture/mesh name after
    // ": ". Keep only the allowlisted reason, not any part of that suffix.
    constexpr const char* reasons[]={"KN5_VISUAL_MISSING_TEXTURE","KN5_VISUAL_UNSUPPORTED_DDS",
        "KN5_VISUAL_UNSUPPORTED_PNG","KN5_VISIBLE_SKINNED_MESH","KN5_SHIFT_ACCESSORY_NOT_OMITTABLE"};
    for(const auto* reason:reasons){
        const auto length=std::strlen(reason);
        if(!std::strncmp(input,reason,length)&&input[length]==':'&&input[length+1]==' ')
            return reason;
    }
    std::size_t n=0;
    while(input[n]){
        const auto c=static_cast<unsigned char>(input[n]);
        if(n==96||c=='/'||c=='\\'||c==':')return "REDACTED";
        out[n]=Safe(c)||c=='.'?static_cast<char>(c):'_';
        ++n;
    }
    out[n]=0;
    return out;
}
} // namespace OutRunVR::AcDebug::Policy
