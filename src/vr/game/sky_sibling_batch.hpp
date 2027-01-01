#pragma once
#include <cstdint>

namespace OutRunVR::SkySibling
{
    // Stack lifetime of one exact 4521C0 display / one tagged physical PMT entry.
    // A different (even nested) source cannot inherit a completed pair.
    class Scope final
    {
        inline static thread_local Scope* current = nullptr;
        inline static thread_local Scope* queueOwner = nullptr;
        inline static thread_local std::uint32_t queueObject = 0, queueTicket = 0;
        inline static thread_local std::uint64_t queueUpload = 0;
        Scope* previous;
        std::uint32_t ticket = 0;
        std::uint64_t uploadDraw = 0, lastPair = 0;
        bool direct=false, exactImmediateEntry=false, inheritedImmediate=false;
    public:
        explicit Scope(bool exact) noexcept : previous(current),direct(exact)
        {
            if (exact || previous) current = exact ? this : nullptr;
        }
        // Only the verified, synchronous 4056D0 invocation may arm an
        // immediate PMT handoff. The native queue must be empty on entry
        // and its immediate-mode flag set. No claim survives that call.
        class QueueCall final
        {
            Scope* prior;
            std::uint32_t object,ticket;
            std::uint64_t upload;
        public:
            QueueCall(bool exact,std::uint32_t id) noexcept :
                prior(queueOwner),object(queueObject),ticket(queueTicket),upload(queueUpload)
            {
                queueOwner=exact && !prior && current && current->direct ? current : nullptr;
                queueObject=queueOwner?id:0;
                queueTicket=0;queueUpload=0;
            }
            ~QueueCall() noexcept {queueOwner=prior;queueObject=object;queueTicket=ticket;queueUpload=upload;}
            QueueCall(const QueueCall&)=delete;
            QueueCall& operator=(const QueueCall&)=delete;
        };
        static bool QueueOpen() noexcept {return queueOwner && current==queueOwner;}
        // The retail 405890 matrix upload precedes 404700 within its
        // synchronous 4056D0 flush. Its post-return deferred mark cannot
        // exist yet. Move the accepted receipt ONCE into the matching
        // physical entry, not into an unrelated descriptor or later pass.
        // A fresh upload can establish another distinct entry independently.
        Scope(bool tagged,bool exactImmediate,std::uint32_t id) noexcept : previous(current)
        {
            if (tagged) {current=this;return;}
            if (exactImmediate && QueueOpen() && id==queueObject)
            {
                exactImmediateEntry=true;
                if (queueTicket && queueTicket==previous->ticket &&
                    queueUpload==previous->uploadDraw && !previous->lastPair)
                {
                    inheritedImmediate=true;
                    ticket=queueTicket; uploadDraw=queueUpload;
                    // Consume only the local handoff, not the renderer's original receipt.
                    previous->ticket=0;previous->uploadDraw=0;
                }
                // Whether or not a source existed before entry, a later
                // native upload inside THIS exact entry may certify it.
                // Never make an earlier queue receipt available twice.
                queueTicket=0;queueUpload=0;
                current=this;
                return;
            }
            current=nullptr;
        }
        ~Scope() noexcept { if (current || previous) current = previous; }
        Scope(const Scope&)=delete;
        Scope& operator=(const Scope&)=delete;

        static void Uploaded(std::uint32_t generation, std::uint64_t draw) noexcept
        {
            if (!current) return;
            current->ticket=generation; current->uploadDraw=draw; current->lastPair=0;
            // Receipt must originate INSIDE the verified native 4056D0 call.
            if (current==queueOwner) {queueTicket=generation;queueUpload=draw;}
        }
        static bool Next(std::uint32_t generation, std::uint64_t source, std::uint64_t draw) noexcept
        {
            if (!current || !generation || current->ticket!=generation || current->uploadDraw!=source ||
                !current->lastPair || draw<=source || draw-source>4 || draw<=current->lastPair)
                return false;
            return draw-current->lastPair==1;
        }
        // Observation only: do not substitute these flags for the gates.
        // owner/ticket/source/pair/contiguous/within-four, all relative to this receipt.
        static unsigned Inspect(std::uint32_t generation, std::uint64_t source, std::uint64_t draw) noexcept
        {
            if (!current) return 0;
            unsigned bits=1u;
            if (current->ticket==generation && generation) bits|=2u;
            if (current->uploadDraw==source) bits|=4u;
            if (current->lastPair) bits|=8u;
            if (current->lastPair && draw>current->lastPair && draw-current->lastPair==1) bits|=16u;
            if (draw>source && draw-source<=4) bits|=32u;
            if (current->exactImmediateEntry) bits|=64u;
            if (current->inheritedImmediate) bits|=128u;
            return bits;
        }
        static unsigned PairState(std::uint32_t generation, std::uint64_t draw) noexcept
        {
            if (!current) return 0;
            return 1u|(current->ticket==generation && generation?2u:0u)|
                (current->lastPair==draw && draw?4u:0u);
        }
        static void Completed(std::uint32_t generation, std::uint64_t began, std::uint64_t ended) noexcept
        {
            if (!current || !generation || current->ticket!=generation || !began || began!=ended ||
                began<=current->uploadDraw || began-current->uploadDraw>4) return;
            if (began-current->uploadDraw==1 || Next(generation,current->uploadDraw,began))
                current->lastPair=began;
        }
    };
}
