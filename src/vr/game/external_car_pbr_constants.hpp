#pragma once
#include <array>
#include <cstring>

namespace OutRunVR::DinoSidecar {
// The PBR shader consumes VS c0..c14 and PS c0..c1. Own the actual
// register values separately from D3DSBT_ALL and from shader identity.
struct ExternalPbrConstantState {
    std::array<float,60> vertex{};
    std::array<float,24> pixel{};
    unsigned pixelRegisters=2;
    bool vertexCaptured=false,pixelCaptured=false;
    template<class Current,class Device>
    bool Capture(Current current,Device* device) noexcept {
        vertexCaptured=pixelCaptured=false;
        if(pixelRegisters!=2&&pixelRegisters!=6)return false;
        vertexCaptured=current()&&device->GetVertexShaderConstantF(0,vertex.data(),15)>=0&&current();
        if(!vertexCaptured)return false;
        pixelCaptured=current()&&device->GetPixelShaderConstantF(0,pixel.data(),pixelRegisters)>=0&&current();
        return pixelCaptured;
    }
    template<class Current,class Device>
    bool VerifyCaptured(Current current,Device* device) const noexcept {
        std::array<float,60> v{};std::array<float,24> p{};
        return current()&&(!vertexCaptured||
            (device->GetVertexShaderConstantF(0,v.data(),15)>=0&&current()&&
                std::memcmp(v.data(),vertex.data(),sizeof(float)*v.size())==0))&&
            (!pixelCaptured||(device->GetPixelShaderConstantF(0,p.data(),pixelRegisters)>=0&&current()&&
                std::memcmp(p.data(),pixel.data(),sizeof(float)*pixelRegisters*4)==0))&&current();
    }
    template<class Current,class Device>
    void RecoverCaptured(Current current,Device* device) const noexcept {
        if(VerifyCaptured(current,device)||!current())return;
        if(vertexCaptured&&current())device->SetVertexShaderConstantF(0,vertex.data(),15);
        if(pixelCaptured&&current())device->SetPixelShaderConstantF(0,pixel.data(),pixelRegisters);
    }
    bool Same(const ExternalPbrConstantState& expected) const noexcept {
        return std::memcmp(vertex.data(),expected.vertex.data(),sizeof(float)*vertex.size())==0&&
            std::memcmp(pixel.data(),expected.pixel.data(),sizeof(float)*pixelRegisters*4)==0;
    }
    template<class Current,class Device>
    bool Verify(Current current,Device* device) const noexcept {
        ExternalPbrConstantState actual;
        actual.pixelRegisters=pixelRegisters;
        return actual.Capture(current,device)&&actual.Same(*this);
    }
    // A corrective write is never an exact restore receipt. Attempt both
    // register banks while the original owner remains restorable.
    template<class Current,class Device>
    bool Finish(Current current,Device* device) const noexcept {
        if(Verify(current,device))return true;
        if(current()){
            device->SetVertexShaderConstantF(0,vertex.data(),15);
            if(current())device->SetPixelShaderConstantF(0,pixel.data(),pixelRegisters);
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
    std::size_t activeCount=Count,capturedCount=0;
    template<class Current,class Read>
    bool Capture(Current current,Read read) noexcept {
        capturedCount=0;
        if(activeCount>Count)return false;
        for(std::size_t i=0;i<activeCount;++i){
            Value value{};
            if(!current()||!read(keys[i],&value)||!current())return false;
            values[i]=value;++capturedCount;
        }
        return current();
    }
    // Install precisely the same descriptor that Verify consumes. Check
    // ownership before and after every driver write; never trust S_OK alone.
    template<class Current,class Write>
    bool Apply(Current current,Write write) const noexcept {
        if(activeCount>Count||!current())return false;
        for(std::size_t i=0;i<activeCount;++i)
            if(!write(keys[i],values[i])||!current())return false;
        return true;
    }
    static bool Same(const Value& a,const Value& b) noexcept {
        return std::memcmp(&a,&b,sizeof(Value))==0;
    }
    template<class Current,class Read>
    bool VerifyRange(Current current,Read read,std::size_t count) const noexcept {
        if(activeCount>Count||count>activeCount)return false;
        for(std::size_t i=0;i<count;++i){
            Value actual{};
            if(!current()||!read(keys[i],&actual)||!current()||
                !Same(actual,values[i]))return false;
        }
        return current();
    }
    template<class Current,class Read>
    bool Verify(Current current,Read read) const noexcept {
        return VerifyRange(current,read,activeCount);
    }
    template<class Current,class Read>
    bool VerifyCaptured(Current current,Read read) const noexcept {
        return VerifyRange(current,read,capturedCount);
    }
    template<class Current,class Read,class Write>
    bool RecoverRange(Current current,Read read,Write write,std::size_t count) const noexcept {
        if(activeCount>Count||count>activeCount)return false;
        bool exact=true;
        for(std::size_t i=0;i<count;++i){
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
    template<class Current,class Read,class Write>
    bool Recover(Current current,Read read,Write write) const noexcept {
        return RecoverRange(current,read,write,activeCount);
    }
    template<class Current,class Read,class Write>
    void RecoverCaptured(Current current,Read read,Write write) const noexcept {
        RecoverRange(current,read,write,capturedCount);
    }
};
} // namespace OutRunVR::DinoSidecar
