#pragma once
#include "dino_external_sidecar.hpp"
namespace OutRunVR::DinoSidecar {
// Share only exact immutable DDS within a texture role. Material factors
// remain separate. Empty maps never alias.
inline bool SameExternalTexture(const Texture& a,const Texture& b) noexcept {
    return !a.dds.empty()&&a.width==b.width&&a.height==b.height&&
        a.mips==b.mips&&a.format==b.format&&a.dds==b.dds;
}
template<class Get>
inline std::vector<unsigned> ExternalTextureAliases(unsigned count,Get get) {
    std::vector<unsigned> aliases(count);
    for(unsigned i=0;i<count;++i){
        aliases[i]=i;
        const auto& src=get(i);
        if(src.dds.empty())continue;
        for(unsigned j=0;j<i;++j)
            if(aliases[j]==j&&SameExternalTexture(src,get(j))){
                aliases[i]=j;break;
            }
    }
    return aliases;
}
struct ExternalTextureAliasPlan {
    std::vector<unsigned> albedo,normal,orm;
};
inline ExternalTextureAliasPlan BuildExternalTextureAliasPlan(const Model& m) {
    return {
        ExternalTextureAliases(static_cast<unsigned>(m.textures.size()),
            [&](unsigned i)->const Texture&{return m.textures[i];}),
        ExternalTextureAliases(static_cast<unsigned>(m.pbrMaterials.size()),
            [&](unsigned i)->const Texture&{return m.pbrMaterials[i].normal;}),
        ExternalTextureAliases(static_cast<unsigned>(m.pbrMaterials.size()),
            [&](unsigned i)->const Texture&{return m.pbrMaterials[i].orm;})
    };
}
// Canonical slots alone own COM references; aliases never AddRef or Release.
template<class Resource>
inline Resource* ResolveExternalTexture(const std::vector<Resource*>& resources,
    const std::vector<unsigned>& aliases,unsigned material) noexcept {
    if(material>=aliases.size())return nullptr;
    const auto i=aliases[material];
    if(i>material||i>=resources.size()||i>=aliases.size()||aliases[i]!=i)return nullptr;
    return resources[i];
}
// Cache only within the already-isolated raw raster owner. A nullptr
// binding is meaningful (disable inherited texture), so track validity
// separately. An unsuccessful setter never publishes a cached state.
template<class Resource>
struct ExternalTextureBindCache {
    std::array<Resource*,4> bound{};
    std::array<bool,4> known{};
    unsigned activeSlots=3;
    void Invalidate() noexcept {known.fill(false);bound.fill(nullptr);}
    // Setter success and a cache hit prove intent, not the actual D3D slot.
    // Read only the active external material slots at the raw raster edge.
    // A null normal/ORM binding is part of the exact material identity.
    template<class Current,class Read>
    bool Verify(unsigned mask,Current current,Read read) const noexcept {
        if((mask!=1u&&mask!=7u&&mask!=15u)||activeSlots>known.size()||mask>=(1u<<activeSlots))return false;
        for(unsigned slot=0;slot<known.size();++slot){
            if(!(mask&(1u<<slot)))continue;
            if(!known[slot]||!current()||!read(slot,bound[slot])||!current())return false;
        }
        return current();
    }
    template<class Current,class Setter>
    bool Bind(unsigned slot,Resource* resource,bool isolated,Current current,Setter set) noexcept {
        if(slot>=known.size()||slot>=activeSlots||!current())return false;
        if(isolated&&known[slot]&&bound[slot]==resource)return true;
        if(!set(slot,resource)||!current()){Invalidate();return false;}
        known[slot]=true;bound[slot]=resource;return true;
    }
};
// A D3DSBT_ALL Apply returning success is not proof of restored samplers.
// Own the original three material-slot references for the whole eye phase,
// including the independently nested dashboard StateBlock.
enum class ExternalTextureRestoreResult { Exact, Repaired, Dirty };
template<class Resource>
class ExternalTextureRestoreWitness {
    std::array<Resource*,4> saved_{};
    unsigned known_=0;
    bool captured_=false,started_=false;
    void Release() noexcept {
        captured_=started_=false;known_=0;
        for(auto& slot:saved_){auto* p=slot;slot=nullptr;if(p)p->Release();}
    }
    template<class Current,class Get>
    static bool Match(unsigned slot,Resource* expected,Current& current,Get& get) noexcept {
        if(!current())return false;
        Resource* actual=nullptr;
        const bool ok=get(slot,&actual)&&actual==expected;
        if(actual)actual->Release();
        return ok&&current();
    }
public:
    unsigned activeSlots=3;
    ExternalTextureRestoreWitness()=default;
    ExternalTextureRestoreWitness(const ExternalTextureRestoreWitness&)=delete;
    ExternalTextureRestoreWitness& operator=(const ExternalTextureRestoreWitness&)=delete;
    ~ExternalTextureRestoreWitness(){Release();}
    template<class Current,class Get>
    bool CaptureRetained(Current current,Get get) noexcept {
        if(started_||activeSlots>saved_.size()||!activeSlots)return false;
        started_=true;
        for(unsigned slot=0;slot<activeSlots;++slot){
            if(!current()||!get(slot,&saved_[slot])||!current())return false;
            ++known_;
        }
        captured_=true;return true;
    }
    template<class Current,class Get>
    bool Capture(Current current,Get get) noexcept {
        if(started_)return false;
        if(CaptureRetained(current,get))return true;
        Release();return false;
    }
    template<class Current,class Get>
    bool VerifyCaptured(Current current,Get get) const noexcept {
        for(unsigned slot=0;slot<known_;++slot)
            if(!Match(slot,saved_[slot],current,get))return false;
        return current();
    }
    template<class Current,class Get,class Set>
    void RecoverCaptured(Current current,Get get,Set set) noexcept {
        for(unsigned slot=0;slot<known_;++slot){
            if(!current())return;
            if(!Match(slot,saved_[slot],current,get)&&current())set(slot,saved_[slot]);
        }
    }
    auto Identity() const noexcept {return saved_;}
    template<class Current,class Get>
    static bool VerifyIdentity(const std::array<Resource*,4>& expected,Current current,Get get,unsigned active=3) noexcept {
        if(active>expected.size())return false;
        for(unsigned slot=0;slot<active;++slot)
            if(!Match(slot,expected[slot],current,get))return false;
        return current();
    }
    template<class Current,class Get>
    bool Verify(Current current,Get get) const noexcept {
        return captured_&&VerifyIdentity(saved_,current,get,known_);
    }
    // Keep the acquired stock refs until every independent owner has
    // recovered. A later shader/constant setter can alter this binding.
    template<class Current,class Get,class Set>
    ExternalTextureRestoreResult Recover(Current current,Get get,Set set) noexcept {
        using Result=ExternalTextureRestoreResult;
        if(!captured_)return Result::Dirty;
        bool repaired=false,failed=false;
        for(unsigned slot=0;slot<known_;++slot){
            if(!current()){failed=true;break;}
            if(Match(slot,saved_[slot],current,get))continue;
            repaired=true;
            // Never restore an old phase over a successor; a failed getter
            // or no-op Apply may still be repaired with the retained ref.
            if(!current()){failed=true;break;}
            if(!set(slot,saved_[slot]))failed=true;
        }
        return failed||!current()?Result::Dirty:repaired?Result::Repaired:Result::Exact;
    }
    void ReleaseCapture() noexcept {Release();}
    template<class Current,class Get,class Set>
    ExternalTextureRestoreResult Finish(Current current,Get get,Set set) noexcept {
        using Result=ExternalTextureRestoreResult;
        if(!captured_)return Result::Dirty;
        const auto expected=saved_;
        const auto count=known_;
        const auto result=Recover(current,get,set);
        ReleaseCapture();
        bool verified=true;
        for(unsigned slot=0;slot<count;++slot)
            if(!Match(slot,expected[slot],current,get))verified=false;
        return verified&&current()?result:Result::Dirty;
    }
};
// Recover each independent binding even after a failed setter. A reset or
// successor owner is different: never write any remaining stale binding.
template<class Current,class... Setters>
bool RestoreExternalBindings(Current current,Setters... setters) noexcept {
    bool ok=true;
    auto step=[&](auto& setter) noexcept {
        if(!current()){ok=false;return;}
        if(!setter())ok=false;
        if(!current())ok=false;
    };
    (step(setters),...);
    return ok&&current();
}
// A raw DIP consumes the physical VB/IB and stream dividers, not setter intent.
// Capture original identities independently of D3DSBT_ALL, with COM ownership.
template<class VB,class IB>
struct ExternalGeometryIdentity {
    VB* vertex=nullptr; IB* index=nullptr;
    unsigned offset=0,stride=0,freq0=0,freq1=0;
    bool Same(const ExternalGeometryIdentity& b) const noexcept {
        return vertex==b.vertex&&index==b.index&&offset==b.offset&&stride==b.stride&&
            freq0==b.freq0&&freq1==b.freq1;
    }
};
template<class VB,class IB>
class ExternalGeometryRead {
public:
    ExternalGeometryIdentity<VB,IB> value{};
    ExternalGeometryRead()=default;
    ExternalGeometryRead(const ExternalGeometryRead&)=delete;
    ExternalGeometryRead& operator=(const ExternalGeometryRead&)=delete;
    ~ExternalGeometryRead(){Release();}
    void Release() noexcept {
        auto* vb=value.vertex;auto* ib=value.index;value={};
        if(vb)vb->Release();
        if(ib)ib->Release();
    }
    template<class Current,class Stream,class Index,class Freq>
    unsigned CapturePrefix(Current current,Stream stream,Index index,Freq freq,
        unsigned limit=4) noexcept {
        unsigned known=0;
        if(known==limit||!current()||!stream(&value.vertex,&value.offset,&value.stride)||!current())return known;
        ++known;
        if(known==limit||!index(&value.index)||!current())return known;
        ++known;
        if(known==limit||!freq(0,&value.freq0)||!current())return known;
        ++known;
        if(known==limit||!freq(1,&value.freq1)||!current())return known;
        return known+1;
    }
    template<class Current,class Stream,class Index,class Freq>
    bool Capture(Current current,Stream stream,Index index,Freq freq) noexcept {
        return CapturePrefix(current,stream,index,freq)==4;
    }
};
template<class VB,class IB,class Current,class Stream,class Index,class Freq>
bool VerifyExternalGeometry(const ExternalGeometryIdentity<VB,IB>& expected,
    Current current,Stream stream,Index index,Freq freq) noexcept {
    ExternalGeometryRead<VB,IB> actual;
    const bool match=actual.Capture(current,stream,index,freq)&&actual.value.Same(expected);
    actual.Release();
    return match&&current();
}
template<class VB,class IB>
class ExternalGeometryRestoreWitness {
    ExternalGeometryRead<VB,IB> saved_;
    unsigned known_=0;
    bool captured_=false,started_=false;
public:
    template<class Current,class Stream,class Index,class Freq>
    bool CaptureRetained(Current current,Stream stream,Index index,Freq freq) noexcept {
        if(started_)return false;
        started_=true;known_=saved_.CapturePrefix(current,stream,index,freq);
        captured_=known_==4;return captured_&&current();
    }
    template<class Current,class Stream,class Index,class Freq>
    bool Capture(Current current,Stream stream,Index index,Freq freq) noexcept {
        if(started_)return false;
        if(CaptureRetained(current,stream,index,freq))return true;
        ReleaseCapture();return false;
    }
    template<class Current,class Stream,class Index,class Freq>
    bool VerifyCaptured(Current current,Stream stream,Index index,Freq freq) const noexcept {
        ExternalGeometryRead<VB,IB> actual;
        const auto& e=saved_.value;const auto& v=actual.value;
        const bool match=actual.CapturePrefix(current,stream,index,freq,known_)==known_&&
            (known_<1||(v.vertex==e.vertex&&v.offset==e.offset&&v.stride==e.stride))&&
            (known_<2||v.index==e.index)&&(known_<3||v.freq0==e.freq0)&&
            (known_<4||v.freq1==e.freq1);
        actual.Release();return match&&current();
    }
    template<class Current,class Stream,class Index,class Freq,class Restore>
    void RecoverCaptured(Current current,Stream stream,Index index,Freq freq,Restore restore) noexcept {
        if(known_&&!VerifyCaptured(current,stream,index,freq)&&current())
            restore(saved_.value,known_);
    }
    auto Identity() const noexcept {return saved_.value;}
    template<class Current,class Stream,class Index,class Freq>
    bool Verify(Current current,Stream stream,Index index,Freq freq) const noexcept {
        return captured_&&VerifyExternalGeometry(saved_.value,current,stream,index,freq);
    }
    template<class Current,class Stream,class Index,class Freq,class Restore>
    ExternalTextureRestoreResult Recover(Current current,Stream stream,Index index,Freq freq,
        Restore restore) noexcept {
        using Result=ExternalTextureRestoreResult;
        if(!captured_)return Result::Dirty;
        if(Verify(current,stream,index,freq))return Result::Exact;
        return current()&&restore(saved_.value)&&current()?Result::Repaired:Result::Dirty;
    }
    void ReleaseCapture() noexcept {captured_=started_=false;known_=0;saved_.Release();}
    template<class Current,class Stream,class Index,class Freq,class Restore>
    ExternalTextureRestoreResult Finish(Current current,Stream stream,Index index,Freq freq,
        Restore restore) noexcept {
        using Result=ExternalTextureRestoreResult;
        if(!captured_)return Result::Dirty;
        const auto expected=saved_.value;
        const auto result=Recover(current,stream,index,freq,restore);
        ReleaseCapture();
        if(result==Result::Dirty||!VerifyExternalGeometry(expected,current,stream,index,freq))return Result::Dirty;
        return result;
    }
};
// Independently own the stock shader and vertex declaration bindings.
template<class VS,class PS,class Decl,class Fvf=std::uint32_t>
struct ExternalPipelineIdentity {
    VS* vertex=nullptr;PS* pixel=nullptr;Decl* declaration=nullptr;Fvf fvf=0;
    bool Same(const ExternalPipelineIdentity& b) const noexcept {
        return vertex==b.vertex&&pixel==b.pixel&&declaration==b.declaration&&fvf==b.fvf;
    }
};
template<class VS,class PS,class Decl,class Fvf=std::uint32_t>
class ExternalPipelineRead {
public:
    ExternalPipelineIdentity<VS,PS,Decl,Fvf> value{};
    ExternalPipelineRead()=default;
    ExternalPipelineRead(const ExternalPipelineRead&)=delete;
    ExternalPipelineRead& operator=(const ExternalPipelineRead&)=delete;
    ~ExternalPipelineRead(){Release();}
    void Release() noexcept {
        auto* v=value.vertex;auto* p=value.pixel;auto* d=value.declaration;value={};
        if(v)v->Release();
        if(p)p->Release();
        if(d)d->Release();
    }
    template<class Current,class Device>
    unsigned CapturePrefix(Current current,Device* d,unsigned limit=3) noexcept {
        unsigned known=0;
        if(known==limit||!current()||d->GetVertexShader(&value.vertex)<0||!current())return known;
        ++known;
        if(known==limit||d->GetPixelShader(&value.pixel)<0||!current())return known;
        ++known;
        // Declaration and FVF are one mutually dependent binding. A partial
        // read must never restore one without knowing the other.
        if(known==limit||d->GetVertexDeclaration(&value.declaration)<0||!current()||
            d->GetFVF(&value.fvf)<0||!current())return known;
        return known+1;
    }
    template<class Current,class Device>
    bool Capture(Current current,Device* d) noexcept {
        return CapturePrefix(current,d)==3;
    }
};
template<class VS,class PS,class Decl,class Fvf=std::uint32_t>
class ExternalPipelineRestoreWitness {
    ExternalPipelineRead<VS,PS,Decl,Fvf> saved_;
    unsigned known_=0;
    bool captured_=false,started_=false;
public:
    template<class Current,class Device>
    bool CaptureRetained(Current current,Device* d) noexcept {
        if(started_)return false;
        started_=true;known_=saved_.CapturePrefix(current,d);
        captured_=known_==3;return captured_&&current();
    }
    template<class Current,class Device>
    bool Capture(Current current,Device* d) noexcept {
        if(started_)return false;
        if(CaptureRetained(current,d))return true;
        ReleaseCapture();return false;
    }
    template<class Current,class Device>
    bool VerifyCaptured(Current current,Device* d) const noexcept {
        ExternalPipelineRead<VS,PS,Decl,Fvf> actual;
        const auto& e=saved_.value;const auto& v=actual.value;
        const bool match=actual.CapturePrefix(current,d,known_)==known_&&
            (known_<1||v.vertex==e.vertex)&&(known_<2||v.pixel==e.pixel)&&
            (known_<3||(v.declaration==e.declaration&&v.fvf==e.fvf));
        actual.Release();return match&&current();
    }
    template<class Current,class Device>
    void RecoverCaptured(Current current,Device* d) noexcept {
        if(!known_||VerifyCaptured(current,d)||!current())return;
        const auto e=saved_.value;
        RestoreExternalBindings(current,
            [&](){return known_<1||d->SetVertexShader(e.vertex)>=0;},
            [&](){return known_<2||d->SetPixelShader(e.pixel)>=0;},
            [&](){return known_<3||(e.fvf?d->SetFVF(e.fvf):d->SetVertexDeclaration(e.declaration))>=0;});
    }
    template<class Current,class Device>
    static bool VerifyIdentity(const ExternalPipelineIdentity<VS,PS,Decl,Fvf>& expected,
        Current current,Device* d) noexcept {
        ExternalPipelineRead<VS,PS,Decl,Fvf> actual;
        const bool match=actual.Capture(current,d)&&actual.value.Same(expected);
        actual.Release();return match&&current();
    }
    auto Identity() const noexcept {return saved_.value;}
    template<class Current,class Device>
    bool Verify(Current current,Device* d) const noexcept {
        return captured_&&VerifyIdentity(saved_.value,current,d);
    }
    template<class Current,class Device>
    ExternalTextureRestoreResult Recover(Current current,Device* d) noexcept {
        using Result=ExternalTextureRestoreResult;
        if(!captured_)return Result::Dirty;
        const auto expected=saved_.value;
        if(Verify(current,d))return Result::Exact;
        const bool restored=RestoreExternalBindings(current,
            [&](){return d->SetVertexShader(expected.vertex)>=0;},
            [&](){return d->SetPixelShader(expected.pixel)>=0;},
            [&](){return (expected.fvf?d->SetFVF(expected.fvf):
                d->SetVertexDeclaration(expected.declaration))>=0;});
        return restored?Result::Repaired:Result::Dirty;
    }
    void ReleaseCapture() noexcept {captured_=started_=false;known_=0;saved_.Release();}
    template<class Current,class Device>
    ExternalTextureRestoreResult Finish(Current current,Device* d) noexcept {
        using Result=ExternalTextureRestoreResult;
        if(!captured_)return Result::Dirty;
        const auto expected=saved_.value;
        const auto result=Recover(current,d);
        ReleaseCapture();
        if(result==Result::Dirty||!VerifyIdentity(expected,current,d))return Result::Dirty;
        return result;
    }
};
// Restore every acquired owner even when an earlier repair fails. Only
// a joint readback after all saved references are released can certify
// the combined stock state; later owners can invalidate earlier ones.
template<class Current,class Geometry,class Textures,class Pipeline,class Verify>
bool FinishExternalStockState(Current current,Geometry geometry,Textures textures,
    Pipeline pipeline,Verify verify) noexcept {
    using Result=ExternalTextureRestoreResult;
    const auto g=geometry();
    const auto t=textures();
    const auto p=pipeline();
    const bool joint=current()&&verify()&&current();
    return joint&&g==Result::Exact&&t==Result::Exact&&p==Result::Exact;
}
// Retained transaction: restore independently, verify while references are
// still owned, and run one bounded corrective sweep for a cross-owner
// mismatch. A repair is never a clean candidate receipt, even if the
// second sweep succeeds. Always release captures, including retirement.
template<class Current,class Geometry,class Textures,class Pipeline,class Verify,class Release>
bool FinishExternalStockStateRetained(Current current,Geometry geometry,Textures textures,
    Pipeline pipeline,Verify verify,Release release) noexcept {
    using Result=ExternalTextureRestoreResult;
    auto recover=[&]() noexcept {
        bool exact=true;
        auto step=[&](auto& owner) noexcept {
            if(!current()){exact=false;return;}
            if(owner()!=Result::Exact)exact=false;
            if(!current())exact=false;
        };
        step(geometry);step(textures);step(pipeline);
        return exact&&current();
    };
    const bool exact=recover();
    const bool joint=current()&&verify()&&current();
    if(!joint&&current())recover();
    release();
    const bool final=current()&&verify()&&current();
    return exact&&joint&&final;
}
// A capture failure has no complete stock snapshot and can never certify
// a clean candidate. Recover only known values, while all acquired COM
// references remain retained. A bounded second pass handles cross-owner
// mutations without touching unknown state or a successor device.
template<class Current,class Recover,class Verify,class Release>
void RecoverExternalStockCaptureFailure(Current current,Recover recover,
    Verify verify,Release release) noexcept {
    if(current())recover();
    if(current()&&!verify()&&current())recover();
    release();
}
} // namespace OutRunVR::DinoSidecar
