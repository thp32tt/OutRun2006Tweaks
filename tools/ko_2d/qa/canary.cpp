#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>
#include <utility>
#include <map>
#include <sstream>
#include <string>
using DWORD=uint32_t;using BYTE=uint8_t;using ImWchar=uint16_t;
constexpr int MAX_PATH=260,D3D_OK=0,PAGE_GUARD=0x100,PAGE_NOACCESS=1,PAGE_READONLY=2,PAGE_READWRITE=4,PAGE_WRITECOPY=8,PAGE_EXECUTE_READ=0x20,PAGE_EXECUTE_READWRITE=0x40,PAGE_EXECUTE_WRITECOPY=0x80,MEM_COMMIT=4096,STATE_MENU=9;
struct MEMORY_BASIC_INFORMATION{int State=0,Protect=0;void* BaseAddress=nullptr;size_t RegionSize=0;};
static bool mock_field_memory=false;
static bool VirtualQuery(const void* p,MEMORY_BASIC_INFORMATION* m,size_t){
 const auto v=(uintptr_t)p;if(!mock_field_memory||v<0x500000||v>=0x980000)return false;
 *m={MEM_COMMIT,PAGE_READWRITE,(void*)0x500000,0x480000};return true;}
static unsigned GetWindowsDirectoryW(wchar_t*,size_t){return 0;}
static bool CryptHashCertificate2(const wchar_t*,int,void*,const BYTE*,DWORD,BYTE*,DWORD*){return false;}
static DWORD GetCurrentThreadId(){return 2;}
struct XY{float x,y;};
struct Font{bool available=true;bool IsGlyphInFont(ImWchar)const{return available;}XY CalcTextSizeA(float,float,int,const char*)const{return {8,8};}};using ImFont=Font;
struct Atlas{ImFont* AddFontFromFileTTF(const char*,float){return nullptr;}};
struct Draw{unsigned count=0;void AddText(ImFont*,float,XY,unsigned,const char*){++count;}};
namespace ImGui{struct IO{XY DisplaySize{1280,720};Atlas* Fonts=nullptr;};inline IO io;inline Draw dl;IO& GetIO(){return io;}Draw* GetBackgroundDrawList(){return &dl;}}
#define IM_COL32(R,G,B,A) ((unsigned)(A)<<24|(unsigned)(B)<<16|(unsigned)(G)<<8|(unsigned)(R))
namespace Module{inline std::filesystem::path DllPath,ExePath;inline void* ExeHandle=nullptr;template<class T=uint8_t> T* exe_ptr(uintptr_t r){return mock_field_memory?reinterpret_cast<T*>(0x400000+r):nullptr;}}
struct dev {int status=0;int TestCooperativeLevel()const{return status;}};
namespace Game{inline int state=9,*current_mode=&state;inline XY scale{2,1.5},*screen_scale=&scale;inline dev device;inline auto D3DDevice_ptr=&device;dev* D3DDevice(){return &device;}}
namespace Settings{inline int UIScalingMode=1;}
struct SafetyHookContext{uintptr_t esp{},esi{},edi{},ecx{},ebx{};};
struct SafetyHookMid{bool on=false;explicit operator bool()const{return on;}};
namespace safetyhook{SafetyHookMid create_mid(uint8_t*,void (*)(SafetyHookContext&)){return {};}}
#include "ko_2d_stock.inl"
int main(){
    auto req=[](bool x){assert(x);};using namespace KoStock2D;
    std::array<const char*,1356> tab{};char title[]="Screen position";tab[0]=title;
    req(!StockMenu::unique(nullptr,title));req(!StockMenu::unique(tab.data(),nullptr));
    req(StockMenu::unique(tab.data(),title)->id==0);tab[950]=title;req(!StockMenu::unique(tab.data(),title));
    tab[950]=nullptr;tab[4]=title;req(!StockMenu::unique(tab.data(),title));tab[4]=nullptr;
    char copy[]="Screen position";req(!StockMenu::unique(tab.data(),copy));
    req(!StockMenu::literal("%s"));req(!StockMenu::literal(""));req(!StockMenu::literal("CSV\n"));req(!StockMenu::literal(std::string(128,'a')));req(StockMenu::literal("Short"));
    std::istringstream cat("137\t목적지\n840\t경로\n");auto& dict=StockMenu::catalog();req(dict.load(cat));
    char txt[]="Destination";tab[137]=txt;req(dict.find(tab.data(),txt)->id==137);
    tab[138]=txt;req(!dict.find(tab.data(),txt));tab[138]=nullptr;
    for(const auto& bad:std::vector<std::string>{"1356\tX","1355\t센티널","1\tA\n1\tB","45\t%s","45\t\xff","10\t","-1\tX","22\tA\x01"}) {
        std::istringstream s(bad);req(!dict.load(s));req(dict.find(tab.data(),txt)->id==137);
    }
    // The six authenticated screenshot-related defaults are available even
    // on a DLL-only update over a catalog that omitted them.
    StockMenu::Catalog statusCatalog;
    for(unsigned id:{541u,897u,1122u,1123u,1140u,1141u})req(statusCatalog.entries[id].ko!=nullptr);
    req(std::string_view(statusCatalog.entries[897].ko)=="코스를 주행해 미션을 잠금 해제하세요!");
    std::istringstream oldStatus("897\t기존 번역\n");
    req(statusCatalog.load(oldStatus));
    req(std::string_view(statusCatalog.entries[897].ko)=="기존 번역");
    req(std::string_view(statusCatalog.entries[1122].ko)=="코스 주행");
    std::istringstream corruptStatus("897\twrong%\n");req(!statusCatalog.load(corruptStatus));
    req(std::string_view(statusCatalog.entries[897].ko)=="기존 번역");
    req(!allow());add_font();req(!admitted&&!active&&!face&&!tried);render();req(!active&&!tried);
    ImFont font;face=&font;admitted=true;tried=true;spr_hook.on=sumo_hook.on=true;
    render();req(active&&owner.load()==2);for(auto& r:StockMenu::rows)req(can_render[r.id]);
    frame[0]={StockMenu::rows[0].ko,0,1,14,1,0xff00ff00,1};count=1;render();req(ImGui::dl.count==0&&drawn&&count==0); // warm-up: stock text alone, never double-print
    frame[0]={StockMenu::rows[0].ko,0,1,14,1,0xff00ff00,1};count=1;render();req(ImGui::dl.count==1&&drawn&&count==0);
    frame[0]={nullptr,120,32,14,1,0xff00ff00,1,KoWrap::by_id(962)};count=1;render();req(ImGui::dl.count==4&&count==0);
    Game::device.status=-1;render();req(!active&&!drawn&&count==0);
    Game::device.status=0;Game::state=0;render();req(!active);
    Game::state=9;font.available=false;render();req(!active);
    font.available=true;render();req(active);invalidate();req(!active&&!face&&!drawn);return 0;
}
