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
    std::array<Resource*,3> bound{};
    std::array<bool,3> known{};
    void Invalidate() noexcept {known.fill(false);bound.fill(nullptr);}
    // Setter success and a cache hit prove intent, not the actual D3D slot.
    // Read only the active external material slots at the raw raster edge.
    // A null normal/ORM binding is part of the exact material identity.
    template<class Current,class Read>
    bool Verify(unsigned mask,Current current,Read read) const noexcept {
        if(mask!=1u&&mask!=7u)return false;
        for(unsigned slot=0;slot<known.size();++slot){
            if(!(mask&(1u<<slot)))continue;
            if(!known[slot]||!current()||!read(slot,bound[slot])||!current())return false;
        }
        return current();
    }
    template<class Current,class Setter>
    bool Bind(unsigned slot,Resource* resource,bool isolated,Current current,Setter set) noexcept {
        if(slot>=known.size()||!current())return false;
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
    std::array<Resource*,3> saved_{};
    bool captured_=false;
    void Release() noexcept {
        captured_=false;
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
    ExternalTextureRestoreWitness()=default;
    ExternalTextureRestoreWitness(const ExternalTextureRestoreWitness&)=delete;
    ExternalTextureRestoreWitness& operator=(const ExternalTextureRestoreWitness&)=delete;
    ~ExternalTextureRestoreWitness(){Release();}
    template<class Current,class Get>
    bool Capture(Current current,Get get) noexcept {
        if(captured_)return false;
        for(unsigned slot=0;slot<saved_.size();++slot){
            if(!current()||!get(slot,&saved_[slot])||!current()){
                Release();return false;
            }
        }
        captured_=true;return true;
    }
    template<class Current,class Get>
    bool Verify(Current current,Get get) const noexcept {
        if(!captured_)return false;
        for(unsigned slot=0;slot<saved_.size();++slot)
            if(!Match(slot,saved_[slot],current,get))return false;
        return current();
    }
    template<class Current,class Get,class Set>
    ExternalTextureRestoreResult Finish(Current current,Get get,Set set) noexcept {
        using Result=ExternalTextureRestoreResult;
        if(!captured_)return Result::Dirty;
        bool repaired=false,failed=false;
        for(unsigned slot=0;slot<saved_.size();++slot){
            if(!current()){failed=true;break;}
            if(Match(slot,saved_[slot],current,get))continue;
            repaired=true;
            // Never restore an old phase over a successor; a failed getter
            // or no-op Apply may still be repaired with the retained ref.
            if(!current()){failed=true;break;}
            if(!set(slot,saved_[slot]))failed=true;
        }
        // Retain only comparison identities after releasing the owned refs.
        // A Release callback can itself escape the original restore.
        const auto expected=saved_;
        Release();
        for(unsigned slot=0;slot<expected.size();++slot)
            if(!Match(slot,expected[slot],current,get))failed=true;
        return failed||!current()?Result::Dirty:repaired?Result::Repaired:Result::Exact;
    }
};
} // namespace OutRunVR::DinoSidecar
