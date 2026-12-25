#pragma once
// Plain data/*.ini and *.lut only. Filesystem access belongs to the CPU
// worker. Format reference: open-ac 526d966, formats/ac/instruments.cpp,
// formats/ac/ac_text.cpp and app/drive.cpp. MIT notice: external_car_kn5.hpp.
#include "external_car_kn5_gear.hpp"
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <map>
#include <string_view>
#include <system_error>

namespace OutRunVR::DinoSidecar {
using Kn5DataFiles=std::map<std::string,std::string>; // lowercase leaf names

namespace Kn5Detail {
struct Rejection {std::string reason;};
inline void Check(bool ok,const char* reason) {
    if(!ok)throw Rejection{reason};
}
} // namespace Kn5Detail

namespace Kn5Gauges {
using Kn5Detail::Check;
using Section=std::map<std::string,std::string>;
using Ini=std::map<std::string,Section>;
using View=std::string_view;
inline std::string Lower(std::string s) {
    for(auto& c:s)if(c>='A' && c<='Z')c=static_cast<char>(c+('a'-'A'));
    return s;
}
inline View Trim(View s) {
    const auto a=s.find_first_not_of(" \t\r\n");
    return a==View::npos?View{}:s.substr(a,s.find_last_not_of(" \t\r\n")-a+1u);
}
template<class F>
inline void Lines(View text,std::size_t maxBytes,F accept) {
    Check(!text.empty() && text.size()<=maxBytes && text.find('\0')==View::npos,
          "KN5_GAUGE_TEXT_SIZE");
    if(text.substr(0,3)=="\xef\xbb\xbf")text.remove_prefix(3);
    while(!text.empty()) {
        const auto n=text.find('\n');
        auto line=text.substr(0,n);
        text.remove_prefix(n==View::npos?text.size():n+1u);
        Check(line.size()<=4096,"KN5_GAUGE_LINE_SIZE");
        line=Trim(line.substr(0,(std::min)(line.find(';'),line.find("//"))));
        if(!line.empty() && line.front()!='#')accept(line);
    }
}
inline Ini ReadIni(View data) {
    Ini ini;
    Section* current=nullptr;
    Lines(data,65536,[&](View line){
        if(line.front()=='[') {
            Check(line.back()==']' && line.size()<=130,"KN5_GAUGE_SECTION");
            const auto name=Lower(std::string(Trim(line.substr(1,line.size()-2))));
            current=nullptr;
            if(name=="speed_indicator" || name=="rpm_indicator" ||
               name=="lod_0" || name.rfind("item_",0)==0) {
                const auto added=ini.emplace(name,Section{});
                Check(added.second && ini.size()<=256,"KN5_GAUGE_SECTION");
                current=&added.first->second;
            }
        }else if(current) {
            const auto eq=line.find('=');
            Check(eq!=View::npos && eq>0 && eq<=128,"KN5_GAUGE_KEY");
            const auto key=Lower(std::string(Trim(line.substr(0,eq))));
            Check(!key.empty() && current->size()<128 &&
                  current->emplace(key,std::string(Trim(line.substr(eq+1)))).second,
                  "KN5_GAUGE_KEY");
        }
    });
    return ini;
}
inline std::string Value(const Section& s,const char* key) {
    const auto it=s.find(key);
    return it==s.end()?std::string{}:it->second;
}
inline float Number(View s) {
    s=Trim(s);
    if(!s.empty() && s.front()=='+') {
        s.remove_prefix(1);
        Check(!s.empty() && s.front()!='-',"KN5_GAUGE_NUMBER");
    }
    Check(!s.empty() && s.size()<=48,"KN5_GAUGE_NUMBER");
    float v=0.f;
    const auto end=s.data()+s.size();
    const auto result=std::from_chars(s.data(),end,v);
    Check(result.ec==std::errc{} && result.ptr==end && std::isfinite(v),
          "KN5_GAUGE_NUMBER");
    return v;
}
inline float Number(const Section& s,const char* key,float fallback) {
    const auto it=s.find(key);
    return it==s.end()?fallback:Number(it->second);
}
// Managed visual streams only. Never log raw mod text or infer a missing
// coordinate. A missing INI field retains its existing default (count 0).
struct GearVectorInfo {
    unsigned position=0,color=0;
    bool omitted=false;
    bool report() const noexcept {return omitted || position==4 || color==4;}
};
inline std::array<float,3> Triple(View s,GearVectorInfo* info=nullptr,bool position=false) {
    if(info) {
        const auto fields=1u+static_cast<unsigned>(std::count(s.begin(),s.end(),','));
        (position?info->position:info->color)=fields;
        if(fields==4) {
            // open-ac 526d966 AcIni::vec3 consumes only the first three.
            // Accept one finite trailing number or a final comma, not
            // arbitrary suffixes. Do not assign alpha or scale semantics.
            const auto last=s.rfind(',');
            const auto tail=Trim(s.substr(last+1));
            if(!tail.empty())Number(tail);
            s=s.substr(0,last);
        }
    }
    std::array<float,3> v{};
    for(unsigned i=0;i<3;++i) {
        const auto split=s.find(',');
        if((split==View::npos)!=(i==2)) {
            Check(info!=nullptr,"KN5_GEAR_VECTOR");
            // Only the extra procedural glyphs are optional. No guessed
            // vector is used for drawing, bindings or coverage.
            info->omitted=true;
            return {};
        }
        v[i]=Number(s.substr(0,split));
        if(i<2)s.remove_prefix(split+1);
    }
    return v;
}
inline bool SafeName(const std::string& leaf,View ext) {
    if(leaf.size()<=ext.size() || leaf.size()>128 || leaf[0]=='.')return false;
    const auto s=Lower(leaf);
    if(s.compare(s.size()-ext.size(),ext.size(),ext)!=0)return false;
    for(const auto c:s)
        if(!((c>='a'&&c<='z') || (c>='0'&&c<='9') || c=='_' || c=='-' ||
             c=='.' || c==' ' || c=='(' || c==')'))return false;
    const auto stem=s.substr(0,s.find('.'));
    if(stem.empty() || stem.back()==' ' || stem=="con" || stem=="aux" ||
       stem=="prn" || stem=="nul" || s=="collider.kn5")return false;
    return !(stem.size()==4 && (stem.rfind("com",0)==0 || stem.rfind("lpt",0)==0) &&
             stem[3]>='0' && stem[3]<='9');
}

// A manager may keep an authored needle mesh at rest if its calibration
// curve is unsupported. These bits are NOT telemetry or binding coverage.
using CurveNote=std::array<char,97>;
struct ManagerDials {
    unsigned staticMask=0;
    std::array<CurveNote,2> notes{};
    GearVectorInfo gear{};
    bool accepts(unsigned live) const noexcept {
        return !(live&staticMask) && (live|staticMask)==DashboardBothNeedles;
    }
};

struct Needle {
    std::string name;
    DashboardBinding binding;
    CurveNote note{};
    bool matched=false,staticCurve=false;
    unsigned count=0;
};
struct CurvePoint {float input;double degrees;};

// Remove a point only when its authored angle lies EXACTLY on the segment.
// Use a dyadic grid, never an epsilon: with |x| <= 100000, |degrees| <= 1440
// the worst product is 200000 * 2880 * 2^32 < INT64_MAX. Non-grid values
// stay in the table. Downsampling by stride would lose dial calibration.
inline bool Straight(const CurvePoint& a,const CurvePoint& b,const CurvePoint& c) noexcept {
    auto scale=[](double x){return x*65536.;};
    for(const auto& p:{a,b,c})
        if(std::trunc(scale(p.input))!=scale(p.input)||
           std::trunc(scale(p.degrees))!=scale(p.degrees))return false;
    auto delta=[&](double x,double y){return static_cast<std::int64_t>(scale(x)-scale(y));};
    return delta(b.input,a.input)*delta(c.degrees,a.degrees)==
           delta(c.input,a.input)*delta(b.degrees,a.degrees);
}

// Only the manager calls this for an otherwise rejected curve. The source
// is already bounded by Lines (4 KiB per line / 16 KiB external LUT).
// gro-ove/actools e5e5c94, LutDataFile.Stringify(): order rows by X.
// Require one authored Y per X. Never choose by row order or STEP.
inline bool RecoverCurve(std::vector<CurvePoint>& points,const char* source,
                         float maxValue,CurveNote& note) {
    Check(!points.empty(),"KN5_GAUGE_INERT_CURVE");
    const unsigned rows=static_cast<unsigned>(points.size());
    auto low=points.front(),high=low;
    for(const auto& p:points){
        low.input=(std::min)(p.input,low.input);high.input=(std::max)(p.input,high.input);
        low.degrees=(std::min)(p.degrees,low.degrees);high.degrees=(std::max)(p.degrees,high.degrees);
    }
    auto report=[&](const char* reason,bool live=false){
        // No car, file or object names, only counts, extrema and fixed labels.
        std::snprintf(note.data(),note.size(),"%s_%s_n%u_k%u_x%.5g_%.5g_deg%.5g_%.5g",
            source,reason,rows,live?static_cast<unsigned>(points.size()):0u,
            double(low.input),double(high.input),low.degrees,high.degrees);
        return live;
    };
    if(low.input< -100000.f || high.input>100000.f)return report("INPUT");
    if(low.degrees< -1440. || high.degrees>1440.)return report("ANGLE");
    const auto less=[](const CurvePoint& a,const CurvePoint& b){return a.input<b.input;};
    const bool sort=!std::is_sorted(points.begin(),points.end(),less);
    if(sort)std::sort(points.begin(),points.end(),less);
    std::size_t kept=0;
    for(const auto p:points){
        if(kept && points[kept-1].input==p.input){
            if(points[kept-1].degrees!=p.degrees)return report("CONFLICT");
        }else points[kept++]=p;
    }
    const bool dedup=kept<points.size();
    points.resize(kept);
    const bool pack=kept>256;
    if(pack){
        kept=0;
        for(const auto p:points){
            while(kept>=2 && Straight(points[kept-2],points[kept-1],p))--kept;
            points[kept++]=p;
        }
        if(kept>256)return report("LIMIT");
        points.resize(kept);
    }
    bool moves=false;
    for(std::size_t i=1;i<points.size();++i){
        const auto& a=points[i-1];const auto& b=points[i];
        if(a.input<maxValue && b.input>0.f &&
           float(a.degrees*.017453292519943295)!=float(b.degrees*.017453292519943295))moves=true;
    }
    if(!moves)return report("INERT");
    return report(pack?"PACK":sort?(dedup?"SORT_DEDUP":"SORT"):"DEDUP",true);
}
inline Needle ReadNeedle(const Ini& ini,const Kn5DataFiles& files,bool speed,
                         bool allowStaticCurve=false) {
    const auto it=ini.find(speed?"speed_indicator":"rpm_indicator");
    Check(it!=ini.end(),speed?"KN5_GAUGE_SPEED_SECTION":"KN5_GAUGE_RPM_SECTION");
    const auto& section=it->second;
    Needle n;
    n.name=Lower(Value(section,"object_name"));
    if(n.name.empty())n.name=speed?"arrow_speed":"arrow_rpm";
    Check(n.name.size()<=512,"KN5_GAUGE_OBJECT_NAME");
    auto& b=n.binding;
    b.kind=speed?DashboardKind::SpeedNeedle:DashboardKind::RpmNeedle;
    const float maxValue=speed?500.f:20000.f; // same bounds as DashboardTelemetry
    std::vector<CurvePoint> points;
    bool repair=false;
    const auto add=[&](float input,double degrees){
        if(points.size()>=256 || std::abs(input)>100000.f || std::abs(degrees)>1440. ||
           (!points.empty() && input<=points.back().input)){
            Check(allowStaticCurve,"KN5_GAUGE_CURVE");
            repair=true;
        }
        points.push_back({input,degrees});
    };
    const auto pair=[&](View line,char sep){
        const auto p=line.find(sep);
        Check(p!=View::npos,"KN5_GAUGE_LUT_SYNTAX");
        add(Number(line.substr(0,p)),Number(line.substr(p+1)));
    };
    const auto lut=Value(section,"lut");
    if(lut.empty()) {
        const float zero=Number(section,"zero",0.f),step=Number(section,"step",0.f),
                    low=Number(section,"min_value",0.f);
        Check(low<maxValue && step!=0.f,"KN5_GAUGE_STEP");
        add(low,zero);
        add(maxValue,double(zero)+double(step)*(double(maxValue)-low));
    }else if(lut.front()=='(') {
        Check(lut.back()==')',"KN5_GAUGE_LUT_SYNTAX");
        View entries(lut.data()+1,lut.size()-2);
        for(;;) {
            const auto end=entries.find('|');
            pair(entries.substr(0,end),'=');
            if(end==View::npos)break;
            entries.remove_prefix(end+1);
        }
    }else {
        Check(SafeName(lut,".lut"),"KN5_GAUGE_LUT_NAME");
        const auto src=files.find(Lower(lut));
        Check(src!=files.end(),"KN5_GAUGE_LUT_MISSING");
        Lines(src->second,16384,[&](View line){pair(line,'|');});
    }
    if(repair && !RecoverCurve(points,lut.empty()?"STEP":lut.front()=='('?"INLINE":"FILE",maxValue,n.note)){
        n.staticCurve=true;
        return n;
    }
    for(const auto& p:points)b.kn5Curve.push_back({p.input,static_cast<float>(p.degrees*.017453292519943295)});
    bool moves=false;
    for(std::size_t j=1;j<b.kn5Curve.size();++j) {
        const auto& p=b.kn5Curve[j-1];
        const auto& q=b.kn5Curve[j];
        if(p[0]<maxValue && q[0]>0.f && p[1]!=q[1])moves=true;
    }
    Check(moves,"KN5_GAUGE_INERT_CURVE");
    return n;
}
inline Kn5GearDisplay ReadGear(View digital,GearVectorInfo* info=nullptr,bool speed=false) {
    Kn5GearDisplay gear;
    for(const auto& entry:ReadIni(digital)) {
        const auto& s=entry.second;
        if(entry.first.rfind("item_",0)!=0 || Lower(Value(s,"type"))!=(speed?"speed":"gear"))continue;
        if(speed){
            const auto units=Lower(Value(s,"units"));
            Check((units.empty() || units=="kmh") && Value(s,"prefix").empty() &&
                  Value(s,"postfix").empty() && Number(s,"decimals",0.f)==0.f,"KN5_SPEED_STYLE");
        }
        Check(gear.parent.empty(),"KN5_GEAR_AMBIGUOUS_ITEM");
        gear.parent=Lower(Value(s,"parent"));
        Check(!gear.parent.empty() && gear.parent.size()<=512,"KN5_GEAR_PARENT");
        gear.size=Number(s,"size",0.01f);
        if(s.count("position"))gear.position=Triple(Value(s,"position"),info,true);
        const auto align=Lower(Value(s,"align"));
        Check(align.empty() || align=="left" || align=="center" || align=="right",
              "KN5_GEAR_ALIGN");
        gear.align=align=="center"?0:align=="right"?1:-1;
        if(s.count("color")) {
            const auto rgb=Triple(Value(s,"color"),info);
            for(unsigned i=0;i<3;++i) {
                Check(rgb[i]>=0.f && rgb[i]<=255.f,"KN5_GEAR_COLOR");
                gear.color[i]=static_cast<std::uint8_t>(rgb[i]);
            }
        }
    }
    return gear;
}

class Profile {
    std::array<Needle,2> needles{};
    Kn5GearDisplay gear{},digitalSpeed{};
    GearVectorInfo gearInfo{};
    DashboardMatrix displayWorld{},speedWorld{};
    bool displayFound=false,speedFound=false,speedAmbiguous=false;
public:
    explicit Profile(const Kn5DataFiles& files,bool managed=false) {
        const auto ini=files.find("analog_instruments.ini");
        Check(ini!=files.end(),"KN5_GAUGE_ANALOG_MISSING");
        const auto ac=ReadIni(ini->second);
        needles[0]=ReadNeedle(ac,files,true,managed);
        needles[1]=ReadNeedle(ac,files,false,managed);
        Check(needles[0].name!=needles[1].name,"KN5_GAUGE_SAME_NODE");
        const auto di=files.find("digital_instruments.ini");
        if(di!=files.end()){
            gear=ReadGear(di->second,managed?&gearInfo:nullptr);
            // Only augment a managed model whose analog speed calibration was
            // already rejected. A digital SPEED section explicitly specifies
            // the true LCD location; never infer a usable analog curve.
            if(managed && needles[0].staticCurve){
                try {
                    GearVectorInfo speedInfo{};
                    auto candidate=ReadGear(di->second,&speedInfo,true);
                    if(!speedInfo.omitted && candidate.align==1)digitalSpeed=std::move(candidate);
                }catch(const Kn5Detail::Rejection&){} // optional unsupported style
            }
        }
    }

    ManagerDials managerDials() const noexcept {
        return {(needles[0].staticCurve?DashboardSpeedNeedleBit:0u) |
                (needles[1].staticCurve?DashboardRpmNeedleBit:0u),
                {needles[0].note,needles[1].note},gearInfo};
    }

    // Called on active nodes only. ARROW_* is an actual transform: all its
    // drawable descendants rotate about the same pivot, never the mesh centre.
    int enter(const std::string& name,unsigned kind,const DashboardMatrix& world,int owner) {
        for(int i=0;i<2;++i) {
            auto& n=needles[static_cast<unsigned>(i)];
            if(name!=n.name)continue;
            Check(kind==1 && !n.matched && owner<0,"KN5_GAUGE_AMBIGUOUS_NODE");
            auto& b=n.binding;
            const double x=world[8],y=world[9],z=world[10];
            const double length=std::sqrt(x*x+y*y+z*z);
            Check(length>1e-8 && std::isfinite(length),"KN5_GAUGE_AXIS");
            for(unsigned j=0;j<3;++j) {
                b.pivot[j]=world[12+j];
                Check(std::abs(b.pivot[j])<=10.f,"KN5_GAUGE_PIVOT");
                b.axis[j]=static_cast<float>(world[8+j]/length);
            }
            n.matched=true;
            owner=i;
        }
        if(!gear.parent.empty() && name==gear.parent) {
            Check(kind==1 && !displayFound && owner<0,"KN5_GEAR_AMBIGUOUS_PARENT");
            displayFound=true;
            displayWorld=world;
        }
        if(!digitalSpeed.parent.empty() && name==digitalSpeed.parent){
            if(kind!=1 || speedFound || owner>=0)speedAmbiguous=true;
            else {speedFound=true;speedWorld=world;}
        }
        return owner;
    }
    void bind(int owner,Model& model) {
        auto& n=needles[static_cast<unsigned>(owner)];
        // Keep node ownership and mesh checks, including the ban on window
        // surfaces and counting needle geometry as exterior body evidence.
        if(n.staticCurve){++n.count;return;}
        auto b=n.binding;
        b.meshIndex=static_cast<std::uint32_t>(model.meshes.size());
        Check(ValidDashboardBinding(b,b.meshIndex+1),"KN5_GAUGE_BINDING");
        model.dashboardBindings.push_back(std::move(b));
        ++n.count;
    }
    unsigned extraGroups() const noexcept {return gear.parent.empty()||gearInfo.omitted?0u:Kn5GearGlyphCount;}
    void finish(Model& model,std::size_t& bytes,float floorY,
                std::size_t budget,unsigned textureLimit) {
        Check(needles[0].count!=0,"KN5_GAUGE_SPEED_MESH_MISSING");
        Check(needles[1].count!=0,"KN5_GAUGE_RPM_MESH_MISSING");
        if(!gear.parent.empty()) {
            Check(displayFound,"KN5_GEAR_PARENT_MISSING");
            const auto first=model.meshes.size();
            std::string why;
            if(!AppendKn5GearDisplay(model,gear,displayWorld,bytes,why,budget,textureLimit,gearInfo.omitted))
                throw Kn5Detail::Rejection{why};
            // Never let a malformed display position move the car when the
            // runtime recomputes the floor over all indexed vertices.
            for(auto i=first;i<model.meshes.size();++i) {
                IndexedMeshBounds bounds{};
                Check(ComputeIndexedMeshBounds(model.meshes[i],bounds) &&
                      bounds.low[1]>=floorY,"KN5_GEAR_FLOOR");
                for(unsigned j=0;j<3;++j)
                    Check(bounds.low[j]>=-10.f && bounds.high[j]<=10.f,"KN5_GEAR_ENVELOPE");
            }
        }
        // A real LCD is optional when the analog mesh was retained at rest.
        // Insufficient draw/texture/memory capacity, unavailable or ambiguous
        // LCD transform, or unsupported style cannot reject a valid body.
        if(speedFound && !speedAmbiguous && model.acMaterials.size()<MaxGroups-1u) {
            std::string ignored;
            (void)AppendKn5DigitalSpeedDisplay(model,digitalSpeed,speedWorld,bytes,ignored,
                                                budget,textureLimit,floorY);
        }
        model.dashboardEnabled=!model.dashboardBindings.empty();
    }
};
} // namespace Kn5Gauges

// Only leaf names go back to the worker. It must verify file identity on
// open and impose the same byte limits before reading into memory.
inline bool Kn5LodZeroName(const std::string& text,std::string& out,std::string& error) {
    out.clear();
    try {
        const auto ini=Kn5Gauges::ReadIni(text);
        const auto lod=ini.find("lod_0");
        Kn5Detail::Check(lod!=ini.end(),"KN5_LOD_0_MISSING");
        auto file=Kn5Gauges::Value(lod->second,"file");
        Kn5Detail::Check(Kn5Gauges::SafeName(file,".kn5"),"KN5_LOD_0_NAME");
        out=std::move(file);
        error.clear();
        return true;
    }catch(const Kn5Detail::Rejection& e){error=e.reason;}
     catch(...){error="KN5_RESOURCE";}
    return false;
}
inline bool Kn5GaugeLutNames(const std::string& text,std::vector<std::string>& out,
                             std::string& error) {
    out.clear();
    try {
        const auto ini=Kn5Gauges::ReadIni(text);
        std::vector<std::string> names;
        for(const auto* key:{"speed_indicator","rpm_indicator"}) {
            const auto section=ini.find(key);
            if(section==ini.end())continue;
            const auto lut=Kn5Gauges::Value(section->second,"lut");
            if(lut.empty() || lut.front()=='(')continue;
            Kn5Detail::Check(Kn5Gauges::SafeName(lut,".lut"),"KN5_GAUGE_LUT_NAME");
            if(names.empty() || Kn5Gauges::Lower(names.front())!=Kn5Gauges::Lower(lut))
                names.push_back(lut);
        }
        out=std::move(names);
        error.clear();
        return true;
    }catch(const Kn5Detail::Rejection& e){error=e.reason;}
     catch(...){error="KN5_RESOURCE";}
    return false;
}
} // namespace OutRunVR::DinoSidecar
