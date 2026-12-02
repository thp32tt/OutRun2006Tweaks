#pragma once
#include <cstdint>

// A private c64 upload authorizes exactly one physical hook entry. A broad
// InternalStereoPass flag is not ownership of nested native GAME setters.
namespace OutRunVR::InternalWvp
{
    struct Ticket {
        const void* device;
        const float* data;
        unsigned first,count;
        bool consumed=false;
    };
    inline thread_local Ticket* Pending=nullptr;
    inline thread_local std::uint64_t OriginalSerial=0;
    inline std::uint64_t Serial() noexcept {return OriginalSerial;}
    inline void NoteOriginalWrite() noexcept {
        if(++OriginalSerial==0)++OriginalSerial;
    }
    class ScopedWrite final {
        Ticket ticket_;
        Ticket* prior_;
    public:
        ScopedWrite(const void* device,unsigned first,const float* data,unsigned count) noexcept
            :ticket_{device,data,first,count},prior_(Pending){Pending=&ticket_;}
        ~ScopedWrite(){Pending=prior_;}
        ScopedWrite(const ScopedWrite&)=delete;
        ScopedWrite& operator=(const ScopedWrite&)=delete;
    };
    inline bool Consume(const void* device,unsigned first,const float* data,unsigned count) noexcept {
        auto* t=Pending;
        if(!t||t->consumed||t->device!=device||t->data!=data||
            t->first!=first||t->count!=count)return false;
        t->consumed=true; // before trampoline: even identical nested arguments are original
        return true;
    }
    template<class Device>
    auto Write(Device* device,unsigned first,const float* data,unsigned count) noexcept
        -> decltype(device->SetVertexShaderConstantF(first,data,count))
    {
        ScopedWrite ticket(device,first,data,count);
        return device->SetVertexShaderConstantF(first,data,count);
    }
}
