#pragma once
#include <cstdint>

namespace OutRunVR::SkySibling
{
    // Stack lifetime of one exact 4521C0 display / one tagged physical PMT entry.
    // A different (even nested) source cannot inherit a completed pair.
    class Scope final
    {
        inline static thread_local Scope* current = nullptr;
        Scope* previous;
        std::uint32_t ticket = 0;
        std::uint64_t uploadDraw = 0, lastPair = 0;
    public:
        explicit Scope(bool exact) noexcept : previous(current)
        {
            if (exact || previous) current = exact ? this : nullptr;
        }
        ~Scope() noexcept { if (current || previous) current = previous; }
        Scope(const Scope&)=delete;
        Scope& operator=(const Scope&)=delete;

        static void Uploaded(std::uint32_t generation, std::uint64_t draw) noexcept
        {
            if (!current) return;
            current->ticket=generation; current->uploadDraw=draw; current->lastPair=0;
        }
        static bool Next(std::uint32_t generation, std::uint64_t source, std::uint64_t draw) noexcept
        {
            if (!current || !generation || current->ticket!=generation || current->uploadDraw!=source ||
                !current->lastPair || draw<=source || draw-source>4 || draw<=current->lastPair)
                return false;
            return draw-current->lastPair==1;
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
