#pragma once
#include <array>
#include <cstring>

namespace OutRunVR::DinoSidecar {
// The PBR shader consumes VS c0..c14 and PS c0..c1. Own the actual
// register values separately from D3DSBT_ALL and from shader identity.
struct ExternalPbrConstantState {
    std::array<float,60> vertex{};
    std::array<float,8> pixel{};
    template<class Current,class Device>
    bool Capture(Current current,Device* device) noexcept {
        return current()&&device->GetVertexShaderConstantF(0,vertex.data(),15)>=0&&
            current()&&device->GetPixelShaderConstantF(0,pixel.data(),2)>=0&&current();
    }
    bool Same(const ExternalPbrConstantState& expected) const noexcept {
        return std::memcmp(vertex.data(),expected.vertex.data(),sizeof(float)*vertex.size())==0&&
            std::memcmp(pixel.data(),expected.pixel.data(),sizeof(float)*pixel.size())==0;
    }
    template<class Current,class Device>
    bool Verify(Current current,Device* device) const noexcept {
        ExternalPbrConstantState actual;
        return actual.Capture(current,device)&&actual.Same(*this);
    }
    // A corrective write is never an exact restore receipt. Attempt both
    // register banks while the original owner remains restorable.
    template<class Current,class Device>
    bool Finish(Current current,Device* device) const noexcept {
        if(Verify(current,device))return true;
        if(current()){
            device->SetVertexShaderConstantF(0,vertex.data(),15);
            if(current())device->SetPixelShaderConstantF(0,pixel.data(),2);
        }
        return false;
    }
};
// Value-only D3D state bank. The caller supplies the exact state keys and
// the physical getter/setter; never infer a restored value from Apply or
// from a cached setter. A corrective write is a dirty receipt, even on S_OK.
template<class Key,class Value,std::size_t Count>
struct ExternalPhysicalStateBank {
    std::array<Key,Count> keys{};
    std::array<Value,Count> values{};
    // A fixed-capacity bank can cover only the active sampler stages.
    std::size_t activeCount=Count;
    template<class Current,class Read>
    bool Capture(Current current,Read read) noexcept {
        if(activeCount>Count)return false;
        for(std::size_t i=0;i<activeCount;++i)
            if(!current()||!read(keys[i],&values[i])||!current())return false;
        return current();
    }
    static bool Same(const Value& a,const Value& b) noexcept {
        return std::memcmp(&a,&b,sizeof(Value))==0;
    }
    template<class Current,class Read>
    bool Verify(Current current,Read read) const noexcept {
        if(activeCount>Count)return false;
        for(std::size_t i=0;i<activeCount;++i){
            Value actual{};
            if(!current()||!read(keys[i],&actual)||!current()||
                !Same(actual,values[i]))return false;
        }
        return current();
    }
    template<class Current,class Read,class Write>
    bool Recover(Current current,Read read,Write write) const noexcept {
        if(activeCount>Count)return false;
        bool exact=true;
        for(std::size_t i=0;i<activeCount;++i){
            if(!current())return false;
            Value actual{};
            const bool matched=read(keys[i],&actual)&&current()&&Same(actual,values[i]);
            if(!matched){
                exact=false;
                if(!current())return false;
                // Continue independent state repairs even after failure.
                // The retained transaction performs final joint readback.
                write(keys[i],values[i]);
                if(!current())return false;
            }
        }
        return exact&&current();
    }
};
} // namespace OutRunVR::DinoSidecar
