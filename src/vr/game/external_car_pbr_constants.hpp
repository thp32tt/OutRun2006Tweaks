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
} // namespace OutRunVR::DinoSidecar
