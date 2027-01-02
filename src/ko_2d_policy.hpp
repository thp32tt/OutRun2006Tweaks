#pragma once
#include <array>
#include <string_view>
#include <cstdint>
#include <charconv>
#include <istream>
#include <string>
namespace StockMenu {
struct Row { unsigned id; const char* ko; };
inline constexpr Row rows[]={
{0, "화면 위치"},
{1, "일반 (4:3)"},
{2, "와이드스크린 (16:9)"},
{3, "범퍼"},
{4, "내부"},
{5, "외부"},
{8, "매우 쉬움"},
{9, "쉬움"},
{10, "보통"},
{11, "어려움"},
{12, "매우 어려움"},
{13, "영어"},
{14, "프랑스어"},
{15, "이탈리아어"},
{16, "독일어"},
{17, "스페인어"},
{18, "켜기"},
{19, "끄기"},
{20, "설정 A"},
{21, "설정 B"},
// Original model and song names remain official spellings, but use the same
// high-DPI glyph path. Localized mode names deliberately share terminology.
{6, "km/h"},
{7, "mph"},
{34, "아웃런 2006: C2C"},
{105, "아웃런 2"},
{106, "아웃런 2 SP"},
{190, "아웃런 2"},
{191, "아웃런 2 SP"},
{211, "아웃런 2006"},
{212, "아웃런 2 SP"},
{291, "아웃런 2"},
{292, "아웃런 2 SP"},
{376, "아웃런 2"},
{377, "아웃런 2 SP"},
{400, "아웃런 2006"},
{401, "아웃런 2 SP"},
{421, "F50"},
{422, "DINO 246 GTS"},
{423, "288 GTO"},
{424, "512 BB"},
{425, "365 GTS/4 DAYTONA"},
{426, "ENZO FERRARI"},
{427, "TESTAROSSA"},
{428, "360 SPIDER"},
{429, "F40"},
{430, "250 GTO"},
{431, "F355 SPIDER"},
{432, "328 GTS"},
{433, "F430"},
{434, "550 BARCHETTA"},
{435, "SUPERAMERICA"},
{436, "F50 (OR)"},
{437, "DINO 246 GTS (OR)"},
{438, "288 GTO (OR)"},
{439, "512 BB (OR)"},
{440, "365 GTS/4 DAYTONA (OR)"},
{441, "ENZO FERRARI (OR)"},
{442, "TESTAROSSA (OR)"},
{443, "360 SPIDER (OR)"},
{444, "F40 (OR)"},
{445, "250 GTO (OR)"},
{446, "F355 SPIDER (OR)"},
{447, "328 GTS (OR)"},
{448, "F430 SPIDER (OR)"},
{449, "550 BARCHETTA (OR)"},
{450, "SUPERAMERICA (OR)"},
{455, "아웃런 2"},
{456, "아웃런 2 SP"},
{467, "SPLASH WAVE"},
{468, "MAGICAL SOUND SHOWER"},
{469, "PASSING BREEZE"},
{470, "RISKY RIDE"},
{471, "SHINY WORLD"},
{472, "NIGHT FLIGHT"},
{473, "LIFE WAS A BORE"},
{474, "RADIATION"},
{475, "NIGHT BIRD"},
{476, "SPLASH WAVE -1986-"},
{477, "MAGICAL SOUND SHOWER -1986-"},
{478, "PASSING BREEZE -1986-"},
{479, "SHAKE THE STREET -1989-"},
{480, "RUSH A DIFFICULTY -1989-"},
{481, "WHO ARE YOU -1989-"},
{482, "KEEP YOUR HEART -1989-"},
{483, "SPLASH WAVE -EURO REMIX-"},
{484, "MAGICAL SOUND SHOWER -EURO REMIX-"},
{485, "PASSING BREEZE -EURO REMIX-"},
{486, "RISKY RIDE -GUITAR MIX -"},
{487, "SHAKE THE STREET"},
{488, "WHO ARE YOU?"},
{489, "RUSH A DIFFICULTY"},
{490, "KEEP YOUR HEART"},
{491, "SHINY WORLD -PROTOTYPE-"},
{492, "NIGHT FLIGHT -PROTOTYPE-"},
{493, "LIFE WAS A BORE -INSTRUMENTAL-"},
{494, "NIGHT FLIGHT -INSTRUMENTAL-"},
{537, "OR2C2C"},
{543, "코스트 투 코스트:"},
{546, "아웃런"},
{669, "아웃런 2"},
{670, "아웃런 2 SP"},
// Screenshot 428: only the already authenticated rows that shipped in the
// v0.1 UTF-8 catalog. DLL-only deltas can run over stale/missing catalog rows;
// Catalog::load continues to prefer any valid caller-provided translation.
{541, "OutRun 마일:"},
{897, "코스를 주행해 미션을 잠금 해제하세요!"},
{1122, "코스 주행"},
{1123, "스테이지 주행"},
{1140, "로그인되지 않음"},
{1141, "로그인 실패"},
};
// Extra translations stay in a local UTF-8 TSV. Never feed the contents to printf.
// Malformed or conflicting catalogs fail as a unit, leaving only built-ins active.
struct Catalog {
    std::array<std::string,1356> data{};
    std::array<Row,1356> entries{};
    Catalog(){for(auto r:rows)entries[r.id]=r;}
    bool load(std::istream& s) {
        std::array<std::string,1356> parsed{};std::string line;size_t bytes=0, count=0;
        while(std::getline(s,line)) {
            bytes+=line.size()+1; if(bytes>512*1024||line.size()>512)return false;
            if(!line.empty()&&line.back()=='\r')line.pop_back();
            if(line.empty())continue;
            const auto t=line.find('\t');if(t==std::string::npos||t==0||t>4||t+1==line.size())return false;
            // Offset slot 1355 is the zero end marker in the authenticated stock table.
            unsigned id{};auto num=std::from_chars(line.data(),line.data()+t,id);
            if(num.ec!=std::errc{}||num.ptr!=line.data()+t||id>=parsed.size()-1||!parsed[id].empty())return false;
            const std::string text=line.substr(t+1);size_t glyphs=0;
            for(size_t k=0;k<text.size();++glyphs) {
                const auto a=(unsigned char)text[k++]; if(a>=32 && a<127 && a!='%')continue;
                unsigned min=0, n=0, cp=0;
                if(a>=0xC2&&a<=0xDF){min=128;n=1;cp=a&31;}else if(a>=0xE0&&a<=0xEF){min=2048;n=2;cp=a&15;}else return false;
                if(k+n>text.size())return false;
                while(n--){unsigned b=(unsigned char)text[k++];if((b&192)!=128)return false;cp=(cp<<6)|(b&63);}
                if(cp<min||(cp>=0xD800&&cp<=0xDFFF)||(cp>=0x80&&cp<=0x9f))return false;
            }
            if(glyphs>96)return false;
            parsed[id]=text;++count;
        }
        if(s.bad()||!count)return false;
        data=std::move(parsed);entries.fill({});for(auto r:rows)entries[r.id]=r;
        for(unsigned id=0;id<data.size();++id)if(!data[id].empty())entries[id]=Row{id,data[id].c_str()};
        return true;
    }
    const Row* find(const char*const* table,const char* key)const noexcept {
        if(!table||!key)return nullptr;
        const Row* hit=nullptr;
        for(unsigned i=0;i<1356;i++) if(table[i]==key){
            if(hit||!entries[i].ko)return nullptr;
            hit=&entries[i];
        }
        return hit;
    }
};
inline Catalog& catalog(){static Catalog c;return c;}
inline const Row* unique(const char*const* t,const char* k)noexcept{return catalog().find(t,k);}
inline bool literal(std::string_view s) noexcept {
    if(s.empty()||s.size()>127)return false;
    for(unsigned char c:s)if(c<32||c>=127||c=='%')return false;
    return true;
}
} // namespace StockMenu
