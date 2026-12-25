#pragma once
// Native AC readout placement, with a small built-in geometric font because
// the original AC fonts normally live outside the user's copied vehicle.
#include "dino_external_sidecar.hpp"

namespace OutRunVR::DinoSidecar {
struct Kn5GearDisplay {
    std::string parent;
    std::array<float,3> position{};
    std::array<std::uint8_t,3> color{{255,255,255}};
    float size=0.01f;
    int align=-1;
};

namespace Kn5GearDetail {
using Vec=std::array<float,3>;
inline float Dot(const Vec& a,const Vec& b) noexcept {
    return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
}
inline bool Unit(Vec& v) noexcept {
    const float n=Dot(v,v);
    if(!std::isfinite(n)||n<1e-8f)return false;
    for(auto& f:v)f/=std::sqrt(n);
    return true;
}
inline Vec Cross(const Vec& a,const Vec& b) noexcept {
    return {{a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]}};
}
inline Texture SolidInk(const std::array<std::uint8_t,3>& color) {
    Texture t;
    t.dds.assign(132u,0);
    const auto put=[&](unsigned pos,unsigned value){
        for(unsigned i=0;i<4;++i)t.dds[pos+i]=static_cast<std::uint8_t>(value>>(8u*i));
    };
    std::memcpy(t.dds.data(),"DDS ",4u);
    put(4,124);put(8,0x2100fu);put(12,1);put(16,1);put(20,4);put(28,1);
    put(76,32);put(80,0x41);put(88,32);put(92,0xff0000u);put(96,0xff00u);
    put(100,0xffu);put(104,0xff000000u);put(108,0x1000u);
    put(128,0xff000000u|(unsigned(color[0])<<16u)|(unsigned(color[1])<<8u)|unsigned(color[2]));
    t.width=t.height=t.mips=1;
    t.format=TextureFormat::ARGB32;
    return t;
}
// First glyph is a dash: do not infer neutral vs reverse from arcade gear 0.
inline constexpr std::uint8_t Pixels[8][5]{
    {0,0,7,0,0},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},
    {5,5,7,1,1},{7,4,7,1,7},{7,4,7,5,7},{7,1,2,2,2}};
inline constexpr std::uint8_t DigitPixels[10][5]{
    {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},
    {5,5,7,1,1},{7,4,7,1,7},{7,4,7,5,7},{7,1,2,2,2},
    {7,5,7,5,7},{7,5,7,1,7}};
} // namespace Kn5GearDetail

inline constexpr unsigned Kn5GearGlyphCount=8u;
inline constexpr unsigned Kn5DigitalSpeedGlyphCount=30u;
inline bool AppendKn5Readout(Model& model,const Kn5GearDisplay& style,
                                 const DashboardMatrix& world,std::size_t& gpuBytes,
                                 std::string& failure,std::size_t budget,
                                 unsigned textureLimit,bool validateOnly,bool speed,float floorY=-10.f) {
    using namespace Kn5GearDetail;
    auto fail=[&](const char* why){failure=why;return false;};
    if(style.parent.empty()||!std::isfinite(style.size)||style.size<0.001f||
       style.size>0.20f||style.align<-1||style.align>1)
        return fail("KN5_GEAR_STYLE");
    for(float f:style.position)
        if(!std::isfinite(f)||std::fabs(f)>2.f)return fail("KN5_GEAR_STYLE");
    Vec right{},up{},origin{};
    for(unsigned j=0;j<3u;++j){
        right[j]=-world[j];up[j]=world[4u+j];
        origin[j]=world[12u+j]+style.position[0]*world[j]+
            style.position[1]*world[4u+j]+style.position[2]*world[8u+j];
        if(!std::isfinite(origin[j])||std::fabs(origin[j])>20.f)
            return fail("KN5_GEAR_TRANSFORM");
    }
    if(!Unit(right)||!Unit(up)||std::fabs(Dot(right,up))>0.02f)
        return fail("KN5_GEAR_TRANSFORM");
    Vec normal=Cross(right,up);
    if(!Unit(normal))return fail("KN5_GEAR_TRANSFORM");
    // A managed unsupported vector omits the glyphs, never parent/style
    // validation. No mesh, binding, ink or resource charge is published.
    if(validateOnly){
        if(model.meshes.size()>MaxGroups||model.textures.size()>textureLimit||
           gpuBytes>budget||model.vertices>MaxVertices||model.triangles>MaxTriangles)
            return fail("KN5_GEAR_BUDGET");
        failure.clear();return true;
    }
    // Follow AC readout's authored -Z face; sub-mm lift avoids z-fighting.
    for(unsigned j=0;j<3u;++j)origin[j]+=normal[j]*0.0003f;
    const unsigned glyphs=speed?Kn5DigitalSpeedGlyphCount:Kn5GearGlyphCount;
    if(model.meshes.size()>MaxGroups-glyphs||model.textures.size()>=textureLimit||
       gpuBytes>budget||model.vertices>MaxVertices||model.triangles>MaxTriangles)
        return fail("KN5_GEAR_BUDGET");
    const auto material=static_cast<unsigned>(model.textures.size());
    std::vector<Mesh> meshes(glyphs);
    unsigned newVertices=0,newTriangles=0;
    const float p=style.size/5.f;
    const float width=speed?11.f*p:3.f*p; // 3 digits, 1 pixel inter-digit spacing
    const float start=-((1.f+static_cast<float>(style.align))*0.5f)*width;
    for(unsigned gear=0;gear<glyphs;++gear){
        auto& m=meshes[gear];
        m.name=std::string(speed?"ac_native_readout_speed_":"ac_native_readout_gear_")+std::to_string(gear);
        const auto* pixels=speed?DigitPixels[gear%10u]:Pixels[gear];
        const float xbase=start+(speed?float(2u-gear/10u)*4.f*p:0.f);
        m.material=material;
        const auto dot=[&](float x,float y){
            const auto point=[&](unsigned j){return origin[j]+right[j]*x+up[j]*y;};
            return Vertex{point(0),point(1),point(2),normal[0],normal[1],normal[2],0.5f,0.5f};
        };
        for(unsigned row=0;row<5u;++row)for(unsigned col=0;col<3u;++col){
            if(!(pixels[row]&(4u>>col)))continue;
            const float x=xbase+static_cast<float>(col)*p;
            const float y=static_cast<float>(4u-row)*p;
            const auto i=static_cast<unsigned>(m.vertices.size());
            m.vertices.push_back(dot(x,y));m.vertices.push_back(dot(x+p,y));
            m.vertices.push_back(dot(x+p,y+p));m.vertices.push_back(dot(x,y+p));
            m.indices.insert(m.indices.end(),{i,i+1u,i+2u,i,i+2u,i+3u});
        }
        // Optional speed glyphs must prove their envelope before publication.
        if(speed){
            IndexedMeshBounds bounds{};
            if(!ComputeIndexedMeshBounds(m,bounds) || bounds.low[1]<floorY)return fail("KN5_SPEED_FLOOR");
            for(unsigned i=0;i<3;++i)if(bounds.low[i]<-10.f || bounds.high[i]>10.f)
                return fail("KN5_SPEED_ENVELOPE");
        }
        newVertices+=static_cast<unsigned>(m.vertices.size());
        newTriangles+=static_cast<unsigned>(m.indices.size()/3u);
    }
    auto texture=SolidInk(style.color);
    const auto added=texture.dds.size()+std::size_t(newVertices)*sizeof(Vertex)+
        std::size_t(newTriangles)*3u*2u;
    if(added>budget-gpuBytes||newVertices>MaxVertices-model.vertices||
       newTriangles>MaxTriangles-model.triangles)return fail("KN5_GEAR_BUDGET");
    model.textures.reserve(model.textures.size()+1u);
    model.meshes.reserve(model.meshes.size()+glyphs);
    model.dashboardBindings.reserve(model.dashboardBindings.size()+glyphs);
    model.textures.push_back(std::move(texture));
    for(unsigned gear=0;gear<glyphs;++gear){
        DashboardBinding b{};
        b.meshIndex=static_cast<unsigned>(model.meshes.size());
        b.kind=speed?DashboardKind::SpeedDigitVisible:DashboardKind::GearVisible;b.gear=gear;
        model.dashboardBindings.push_back(b);
        model.meshes.push_back(std::move(meshes[gear]));
    }
    gpuBytes+=added;
    model.vertices+=newVertices;model.triangles+=newTriangles;
    model.dashboardEnabled=true;
    failure.clear();
    return true;
}
inline bool AppendKn5GearDisplay(Model& model,const Kn5GearDisplay& style,
                                 const DashboardMatrix& world,std::size_t& gpuBytes,
                                 std::string& failure,std::size_t budget=MaxGpuPayloadBytes,
                                 unsigned textureLimit=MaxMaterials,bool validateOnly=false) {
    return AppendKn5Readout(model,style,world,gpuBytes,failure,budget,textureLimit,validateOnly,false);
}
inline bool AppendKn5DigitalSpeedDisplay(Model& model,const Kn5GearDisplay& style,
                                        const DashboardMatrix& world,std::size_t& bytes,
                                        std::string& why,std::size_t budget,unsigned textureLimit,float floorY) {
    return AppendKn5Readout(model,style,world,bytes,why,budget,textureLimit,false,true,floorY);
}
} // namespace OutRunVR::DinoSidecar
