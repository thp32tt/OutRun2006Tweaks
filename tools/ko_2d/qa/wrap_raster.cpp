// Real Dear ImGui atlas/rasterizer test; no game, GPU, Windows or runtime hook.
#include <imgui.h>
#include <array>
#include <cassert>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <set>
#include "ko_2d_wrap.hpp"
int main(int argc,char** argv){
 assert(argc==2);IMGUI_CHECKVERSION();ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;
 io.BackendFlags|=ImGuiBackendFlags_RendererHasTextures;auto& p=ImGui::GetPlatformIO();p.Renderer_TextureMaxWidth=4096;p.Renderer_TextureMaxHeight=4096;
 io.DeltaTime=1.f/60;ImFontConfig cfg{};cfg.FontNo=1; // KR face from NotoSansCJK-Regular.ttc
 ImFont* f=io.Fonts->AddFontFromFileTTF(argv[1],20.f,&cfg);assert(f);
 int quads=0,cases=0;std::set<unsigned> glyphs;
 for(auto wh:std::array<std::array<float,2>,3>{{{640,480},{1920,1080},{3440,1440}}}){
 io.DisplaySize={wh[0],wh[1]};ImGui::NewFrame();auto* d=ImGui::GetBackgroundDrawList();
 float size=16.f*std::min(wh[0]/640.f,wh[1]/480.f);auto* baked=f->GetFontBaked(size);
 for(auto& e:KoWrap::entries) for(unsigned alignment:{1u,2u,4u}){
  auto measure=[&](const char* s){return f->CalcTextSizeA(size,FLT_MAX,0,s);};KoWrap::Layout v{};
  float origin=alignment==1?wh[0]*.1f:alignment==2?wh[0]*.9f:wh[0]*.5f;
  assert(KoWrap::layout(e,origin,40,size,alignment,wh[0],wh[1],measure,v));
  for(unsigned j=0;j<v.n;++j){
   int ink=0;const unsigned char* s=(const unsigned char*)v.lines[j].text;
   while(*s){unsigned cp=*s++;if(cp>=0xe0){cp=(cp&15)<<12;cp|=(*s++&63)<<6;cp|=*s++&63;}else assert(cp<128);
     assert(f->IsGlyphInFont((ImWchar)cp));auto* glyph=baked->FindGlyphNoFallback((ImWchar)cp);assert(glyph);if(cp!=' '){++ink;assert(glyph->Visible);}glyphs.insert(cp);}
   int before=d->VtxBuffer.Size;d->AddText(f,size,{v.lines[j].x,v.lines[j].y},~0u,v.lines[j].text);
   assert((d->VtxBuffer.Size-before)==ink*4);quads+=ink;
  }++cases;
 }
 ImGui::Render();assert(ImGui::GetDrawData()->TotalVtxCount>0);
 for(auto* t:ImGui::GetDrawData()->Textures[0]){if(t->Status==ImTextureStatus_WantCreate){t->SetTexID((ImTextureID)(uintptr_t)t);t->SetStatus(ImTextureStatus_OK);}else if(t->Status==ImTextureStatus_WantUpdates)t->SetStatus(ImTextureStatus_OK);}
 }
 std::printf("real ImGui %s layouts=%d unique_codepoints=%zu glyph_quads=%d modes=640x480,1920x1080,3440x1440\n",IMGUI_VERSION,cases,glyphs.size(),quads);
 ImGui::DestroyContext();
}