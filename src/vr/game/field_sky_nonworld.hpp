#pragma once
#include <cstddef>
#include <cstring>

// A field-only observation. No extra device query, frame stamp or file write.
namespace OutRunVR::FieldSky::FlatProbe
{
    // The high nibble describes the enclosing R13 legacy draw. Only record
    // while START evidence is armed; a normal launch never arms this window.
    inline thread_local unsigned char activeMask=0;
    class MaskScope final
    {
        const bool enabled;
        unsigned char prior=0;
    public:
        MaskScope(bool observe,bool changed) noexcept : enabled(observe)
        {
            if(!enabled)return;
            prior=activeMask;
            activeMask=prior ? 0x30 : (changed ? 0x10 : 0x20);
        }
        ~MaskScope() { if(enabled)activeMask=prior; }
        MaskScope(const MaskScope&)=delete;
        MaskScope& operator=(const MaskScope&)=delete;
    };

    // Add optional tokens at the existing batch flush, not on each draw.
    // Even in an exceptionally long batch, preserve every original row.
    struct Notes final
    {
        struct Row { std::size_t end; unsigned value, wvp; };
        Row rows[8]{};
        unsigned count=0;
        void Queue(std::size_t used,unsigned value,unsigned wvp=0) noexcept
        {
            if(value && count<8 && used>=2) rows[count++]={used-2,value,wvp};
        }
        template<std::size_t N>
        void Attach(char (&text)[N],std::size_t& used) noexcept
        {
            constexpr char digits[]="0123456789abcdef";
            constexpr std::size_t width=12; // " nw=01234567"
            if(!count)return;
            // Move each slice once, from last to first. Under pressure drop
            // only the optional tokens, not the records or their terminators.
            if(used+count*width<N) {
                std::size_t end=used;
                std::size_t slots=count;
                for(unsigned i=0;i<count;++i)slots+=rows[i].wvp!=0;
                // Optional WVP notes may never displace an existing nw token.
                const bool withWvp=used+slots*width<N;
                if(!withWvp)slots=count;
                used+=slots*width;
                text[used]='\0';
                while(count) {
                    const auto row=rows[--count];
                    const auto dest=row.end+slots*width;
                    std::memmove(text+dest,text+row.end,end-row.end);
                    end=row.end;
                    const auto put=[&](const char* key,unsigned word) {
                        const auto pos=row.end+(--slots)*width;
                        std::memcpy(text+pos,key,4);
                        for(unsigned j=0;j<8;++j)
                            text[pos+4+j]=digits[(word>>(28u-j*4u))&15u];
                    };
                    put(" nw=",row.value);
                    if(withWvp && row.wvp)put(" wp=",row.wvp);
                }
            }
            count=0;
        }
    };
}
