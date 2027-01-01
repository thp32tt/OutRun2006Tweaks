// Real ImGui fonts and glyph geometry, no game, GPU, Windows or runtime hook.
#include <imgui.h>
#include <array>
#include <cassert>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>
#include <vector>
#include "ko_2d_policy.hpp"
#include "ko_2d_format.hpp"
int main(int argc,char**argv){
    assert(argc==3);std::ifstream input(argv[2]);StockMenu::Catalog catalog;assert(catalog.load(input));
    unsigned rows=0;for(const auto& e:catalog.entries)if(e.ko)++rows;assert(rows==1143);
    std::vector<std::string> labels;
    for(const auto& r:StockMenu::rows)labels.emplace_back(r.ko);
    for(unsigned id:{897u,967u,968u,969u,1092u,1093u,1094u,1122u,1123u})labels.emplace_back(catalog.entries[id].ko);
    labels.emplace_back("고스트 차량과 점수 데이터를");labels.emplace_back("온라인 순위표에 올릴까요?");
    for(const auto& f:Ko2DFormat::entries){std::array<char,384> out{};assert(Ko2DFormat::compose(f.ko,f.kind,f.kind=='d'?"17":"Racer01",out));labels.emplace_back(out.data());}
    IMGUI_CHECKVERSION();ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;
    io.BackendFlags|=ImGuiBackendFlags_RendererHasTextures;auto& p=ImGui::GetPlatformIO();p.Renderer_TextureMaxWidth=4096;p.Renderer_TextureMaxHeight=4096;
    io.DeltaTime=1.f/60;ImFontConfig cfg{};cfg.FontNo=1;
    auto* face=io.Fonts->AddFontFromFileTTF(argv[1],20.f,&cfg);assert(face);
    unsigned checked=0;std::set<unsigned> glyphs;
    for(auto wh:std::array<std::array<float,2>,3>{{{640,480},{1920,1080},{3440,1440}}}){
        io.DisplaySize={wh[0],wh[1]};ImGui::NewFrame();auto* list=ImGui::GetBackgroundDrawList();
        const float size=16.f*std::min(wh[0]/640.f,wh[1]/480.f);auto* baked=face->GetFontBaked(size);
        for(const auto& label:labels){
            unsigned ink=0;
            for(auto* s=reinterpret_cast<const unsigned char*>(label.c_str());*s;){
                unsigned cp=*s++;if(cp>=0xe0){cp=(cp&15)<<12;cp|=(*s++&63)<<6;cp|=*s++&63;}else if(cp>=0xc2){cp=(cp&31)<<6;cp|=*s++&63;}else assert(cp<128);
                assert(face->IsGlyphInFont(static_cast<ImWchar>(cp)));const auto* g=baked->FindGlyphNoFallback(static_cast<ImWchar>(cp));assert(g);if(cp!=' '){assert(g->Visible);++ink;}glyphs.insert(cp);
            }
            const auto dim=face->CalcTextSizeA(size,FLT_MAX,0,label.c_str());
            assert(dim.x>0&&dim.y>0&&dim.x<=wh[0]&&dim.y<=wh[1]);
            const int before=list->VtxBuffer.Size;list->AddText(face,size,{(wh[0]-dim.x)*.5f,16.f},0xffffffff,label.c_str());assert(list->VtxBuffer.Size-before==int(ink*4));++checked;
        }
        ImGui::Render();assert(ImGui::GetDrawData()->TotalVtxCount>0);
        for(auto* tex:ImGui::GetDrawData()->Textures[0]){if(tex->Status==ImTextureStatus_WantCreate){tex->SetTexID((ImTextureID)(uintptr_t)tex);tex->SetStatus(ImTextureStatus_OK);}else if(tex->Status==ImTextureStatus_WantUpdates)tex->SetStatus(ImTextureStatus_OK);}
    }
    printf("real ImGui glyph cases=%u distinct=%zu rendered label count=%zu loaded catalog=%u (Noto fallback; not Windows/actual scene)\n",checked,glyphs.size(),labels.size(),rows);ImGui::DestroyContext();
}
