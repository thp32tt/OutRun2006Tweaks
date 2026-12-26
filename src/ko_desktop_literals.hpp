#pragma once
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>
namespace KoDesktop {
struct Row { uint16_t id; const char* text; };
static constexpr Row rows[] = {
#include "ko_desktop_literal_rows.inc"
};
static_assert(sizeof(rows)/sizeof(*rows)==1125);
inline const Row* lookup(const char* const* t,const char* ptr) {
    const Row* result=nullptr;
    if(!t || !ptr) return nullptr;
    // Re-evaluate the live table rather than retaining stale language pointers.
    // A shared address is accepted only if all IDs at that address map identically.
    for(size_t i=0;i<1356;i++) if(t[i]==ptr) {
        auto row=std::lower_bound(std::begin(rows),std::end(rows),i,[](const Row& a,size_t id){return a.id<id;});
        if(row==std::end(rows)||row->id!=i || (result&&strcmp(result->text,row->text)!=0)) return nullptr;
        result=row;
    }
    return result;
}
inline bool mask(const char* original,std::array<char,240>& blank){
    if(!original) return false;
    size_t n=0;for(;n<blank.size() && original[n];++n){}
    if(!n || n>=blank.size()) return false;
    for(size_t i=0;i<n;i++){
        const unsigned char v=static_cast<unsigned char>(original[i]);
        if(v=='%' || v>=127 || (v<32 && v!='\n' && v!='\r' && v!='\t')) return false;
        blank[i]=v<32?char(v):' ';
    }
    blank[n]=0;return true;
}
}
