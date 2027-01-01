#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
#include "field_sky_nonworld.hpp"
#endif

// Bounded diagnostic windows, armed by the original 4521C0 START, not
// the menu mode. No D3D queries, native object ownership, heap or per-draw I/O.
// The renderer and its producer already share a thread-local PMT queue.
namespace OutRunVR::FieldSky
{
    class StartEvidence final
    {
        struct Observation
        {
            unsigned sources=0, phases=0, plans=0, in=0, out=0, dropIn=0, dropOut=0;
            unsigned queued=0, tags=0, match=0, rejected=0, published=0;
            unsigned rot=0, fixed=0, flat=0, single=0, bad=0;
            unsigned pose=0, left=0, right=0, attempted=0, restored=0;
            unsigned sourceKey=0, routeKey=0, skyKeeps=0, skyVeto=0;
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
            unsigned why=0, wvp=0;
            unsigned unbound=0, claimed=0;
            unsigned sceneWorld=0, sceneFlat=0, sceneUnknown=0;
            unsigned sceneMasked=0, sceneSingle=0, sceneBad=0;
#endif
        } x;
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
        FlatProbe::Notes notes{};
        // Separate bounded record. The historical sky_start format/batch
        // remains byte-for-byte intact; new lines share the same epoch/tick.
        // Never save addresses, matrices, pixels or per-draw file I/O.
        struct LateDetail
        {
            struct Gate { std::uint64_t source,draw; unsigned word; };
            struct Pair { std::uint64_t began,ended; unsigned word; };
            struct Unknown { std::uint64_t draw; unsigned api,type,count; };
            Gate gates[8]{};
            Pair pairs[4]{};
            Unknown unknown[4]{};
            unsigned gateCount=0,pairCount=0,unknownCount=0;
            unsigned gateOverflow=0,pairOverflow=0,unknownOverflow=0;
        } detail{};
        char detailBatch[4096]{};
        std::size_t detailUsed=0;
        template<class Flush>
        void FlushLate(Flush flush) noexcept
        {
            if(detailUsed){flush(detailBatch,detailUsed);detailUsed=0;}
        }
        template<class Flush>
        void FinishLate(std::uint64_t tick,std::uint64_t epoch,unsigned mode,
                        const char* build,Flush flush) noexcept
        {
            if(!detail.gateCount&&!detail.pairCount&&!detail.unknownCount)return;
            char line[1024]{};
            std::size_t pos=0;
            const auto add=[&](const char* fmt,auto... args) noexcept {
                if(pos>=sizeof(line))return;
                const int n=std::snprintf(line+pos,sizeof(line)-pos,fmt,args...);
                if(n<0 || static_cast<std::size_t>(n)>=sizeof(line)-pos){pos=sizeof(line);return;}
                pos+=static_cast<std::size_t>(n);
            };
            const auto u64=[](std::uint64_t n) noexcept {return static_cast<unsigned long long>(n);};
            add("tick=%llu sky_gate epoch=%llu mode=%u build=%.16s gates=",u64(tick),u64(epoch),mode,build);
            for(unsigned i=0;i<detail.gateCount;++i) {
                const auto& g=detail.gates[i];
                add("%s%llu,%llu,%08x",i?";":"",u64(g.source),u64(g.draw),g.word);
            }
            add(" pairs=");
            for(unsigned i=0;i<detail.pairCount;++i) {
                const auto& p=detail.pairs[i];
                add("%s%llu,%llu,%04x",i?";":"",u64(p.began),u64(p.ended),p.word);
            }
            add(" unknown=");
            for(unsigned i=0;i<detail.unknownCount;++i) {
                const auto& u=detail.unknown[i];
                add("%s%llu,%u,%u,%u",i?";":"",u64(u.draw),u.api,u.type,u.count);
            }
            add(" overflow=%u/%u/%u\r\n",detail.gateOverflow,detail.pairOverflow,detail.unknownOverflow);
            if(pos<sizeof(line)) {
                if(detailUsed+pos>=sizeof(detailBatch))FlushLate(flush);
                std::memcpy(detailBatch+detailUsed,line,pos);detailUsed+=pos;
            }
            detail={};
        }
#endif
        static constexpr unsigned Limit=320;
        bool armed=false;
        unsigned frames=0;
        unsigned lateTick=0, lateRows=0, lateBurst=0, terminalRows=0;
        unsigned previousMode=0xffffffffu, previousPhase=0, sourcePhase=0;
        bool sourceSeen=false, terminalWindow=false;
        char batch[4096]{};
        std::size_t used=0;

        static constexpr unsigned LateLimit=2048, TerminalLimit=384, Burst=96;
        static bool RaceMode(unsigned m) noexcept
        {
            return (m>=13u && m<=16u) || (m>=19u && m<=21u);
        }
        bool SampleLate() const noexcept
        {
            if(terminalWindow && lateBurst) return terminalRows<TerminalLimit;
            return lateRows<LateLimit && (lateBurst ||
                (previousMode==16u && lateTick%240u<8u));
        }

        static void Mix(unsigned& key, unsigned value) noexcept
        {
            key=(key^value)*16777619u;
        }
    public:
        bool Active() const noexcept { return armed && (frames<Limit || SampleLate()); }
        // Reset/ResetEx can interrupt a draw before the closing Present.
        // Keep completed receipts (including queued notes) and sample budgets.
        void DiscardOpenFrame() noexcept
        {
            x={};
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
            detail={};
#endif
            sourcePhase=0;
            sourceSeen=false;
        }
        void Source(unsigned mode,unsigned phase,unsigned a,unsigned b,unsigned c,
                    unsigned d,unsigned e,unsigned f) noexcept
        {
            if(mode==13) armed=true;
            if(armed) {
                if(mode>=19u && mode<=21u)terminalWindow=true;
                if(frames>=Limit && (mode!=previousMode ||
                    (phase==3u && previousPhase!=3u)))
                    lateBurst=Burst;
                sourcePhase|=phase;
                sourceSeen=true;
            }
            if(!Active())return;
            ++x.sources;
            x.phases|=phase;
            Mix(x.sourceKey,a); Mix(x.sourceKey,b); Mix(x.sourceKey,c);
            Mix(x.sourceKey,d); Mix(x.sourceKey,e); Mix(x.sourceKey,f);
        }
        void Plan(unsigned in,unsigned out,unsigned di,unsigned dout) noexcept
        {
            if(!Active())return;
            ++x.plans;
            x.in|=in; x.out|=out; x.dropIn|=di; x.dropOut|=dout;
        }
        void Queued(unsigned obj) noexcept
        {
            if(!Active())return;
            ++x.queued;
            Mix(x.sourceKey,obj);
        }
        void Tag(unsigned obj,unsigned passMask) noexcept
        {
            if(!Active())return;
            ++x.tags;
            Mix(x.sourceKey,obj); Mix(x.sourceKey,passMask);
        }
        void Rejected() noexcept { if(Active())++x.rejected; }
        void Match(unsigned obj,unsigned pass) noexcept
        {
            if(!Active())return;
            ++x.match;
            Mix(x.routeKey,obj); Mix(x.routeKey,pass);
        }
        void Draw(const char* route,bool prepared,bool world,bool fixed,
                  unsigned pose,bool la,unsigned left,bool ra,unsigned right,
                  bool restored,std::uintptr_t shader,
                  [[maybe_unused]] unsigned char flatReason=0) noexcept
        {
            if(!Active())return;
            // These are actual R7 outcomes, not a count of matrices computed.
            // A single-eye route (including an offscreen call) is not itself
            // a failed HRESULT. Keep the first failure; otherwise the last pair.
            const bool failed=!restored || (la && (left>>31)) ||
                (ra && (right>>31)) || (prepared && !ra && right!=0x8000000au && (right>>31));
            if(!x.bad) {
                x.left=left; x.right=right; x.attempted=(la?1u:0u)|(ra?2u:0u);
                x.restored=restored?1u:0u;
            }
            if(failed)++x.bad;
            if(!la || !ra)++x.single;
            else if(!world) {
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
                // One byte per completed pair, first in the low byte. Bit
                // 31 denotes additional flat draws beyond the first four.
                if(flatReason) {
                    if(x.flat<4)
                        x.why|=static_cast<unsigned>(FlatProbe::activeMask|flatReason)<<(8u*x.flat);
                    else x.why|=0x80000000u;
                }
#endif
                ++x.flat;
            }
            else { ++x.rot; if(fixed)++x.fixed; }
            if(pose)x.pose=pose;
            Mix(x.routeKey,static_cast<unsigned>(shader));
            Mix(x.routeKey,(world?1u:0u)|(fixed?2u:0u)|(prepared?4u:0u));
            if(route)for(const char* p=route;*p;++p)
                Mix(x.routeKey,static_cast<unsigned char>(*p));
        }
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
        bool WantsWvp() const noexcept
        {
            return Active() && (frames<Limit || lateBurst) && !x.wvp;
        }
        void NoteWvp(unsigned value) noexcept { if(WantsWvp())x.wvp=value; }
        void LateSky(bool consumed) noexcept
        {
            if(Active()) ++(consumed ? x.claimed : x.unbound);
        }
        void LateGate(std::uint64_t source,std::uint64_t draw,unsigned code,
                      unsigned shaderDelta,unsigned drawDelta,unsigned scope) noexcept
        {
            if(!Active())return;
            if(detail.gateCount<8u)
                detail.gates[detail.gateCount++]={source,draw,(code<<24)|(shaderDelta<<16)|(drawDelta<<8)|scope};
            else ++detail.gateOverflow;
        }
        void LatePair(std::uint64_t began,std::uint64_t ended,unsigned flags,unsigned scope) noexcept
        {
            if(!Active())return;
            if(detail.pairCount<4u)
                detail.pairs[detail.pairCount++]={began,ended,(flags<<8)|scope};
            else ++detail.pairOverflow;
        }
        // Untagged R7 draws only. This is not a background-pixel detector.
        // Failure/single buckets are disjoint from clean pairs. Missing rows
        // and the R13 mask are subcounts of flat, not additional draws.
        void Scene(const char* route,bool world,bool la,unsigned left,bool ra,
                   unsigned right,bool restored,bool missing,
                   std::uint64_t draw=0,unsigned api=0,unsigned type=0,unsigned count=0) noexcept
        {
            if(!Active())return;
            if(!ra && route && (std::strcmp(route,"OFFSCREEN_SINGLE")==0 ||
                                std::strcmp(route,"BASE_BYPASS_SINGLE")==0))return;
            if(!restored || (la && (left>>31)) ||
               ((ra || right!=0x8000000au) && (right>>31))) ++x.sceneBad;
            else if(!la || !ra)++x.sceneSingle;
            else if(world)++x.sceneWorld;
            else {
                ++x.sceneFlat;
                if(missing) {
                    ++x.sceneUnknown;
                    if(draw && api) {
                        if(detail.unknownCount<4u)
                            detail.unknown[detail.unknownCount++]={draw,api,type,count};
                        else ++detail.unknownOverflow;
                    }
                }
                if(FlatProbe::activeMask==0x10u)++x.sceneMasked;
            }
        }
#endif
        void SkyMask(unsigned veto) noexcept
        {
            if(!Active())return;
            if(!veto)++x.skyKeeps;
            x.skyVeto|=veto;
        }
        void Published(unsigned id) noexcept { if(Active())x.published=id; }

        template<class Flush>
        void Finish(std::uint64_t tick,std::uint64_t epoch,unsigned mode,
                    unsigned pending,unsigned framePose,unsigned reason,unsigned hr,
                    bool eligible,bool direct,bool deferred,bool held,
                    const char* build,Flush flush) noexcept
        {
            if(!armed)return;
            const bool startup=frames<Limit;
            if(!startup) {
                // Includes GOAL exits with no sky producer on that frame.
                if(mode>=19u && mode<=21u) terminalWindow=true;
                else if(RaceMode(mode)) terminalWindow=false;
                if(mode!=previousMode && (RaceMode(mode) || RaceMode(previousMode)))
                    lateBurst=Burst;
            }
            const bool emit=Active();
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
            const bool flatWindow=RaceMode(mode) && (startup || lateBurst!=0);
#endif
            const bool terminal=!startup && terminalWindow && lateBurst;
            previousMode=mode;
            previousPhase=sourceSeen?sourcePhase:0;
            sourcePhase=0;
            sourceSeen=false;
            if(!startup) {
                ++lateTick;
                if(lateBurst)--lateBurst;
            }
            if(!emit) {
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
                notes.Attach(batch,used);
                detail={};
                FlushLate(flush);
#endif
                if(used) { flush(batch,used); used=0; }
                x={};
                return;
            }
            char extra[112]{};
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
            if(x.sceneWorld || x.sceneFlat || x.sceneSingle || x.sceneBad)
                std::snprintf(extra,sizeof(extra)," scene=%u/%u/%u/%u/%u/%u",
                    x.sceneWorld,x.sceneFlat,x.sceneUnknown,x.sceneMasked,x.sceneSingle,x.sceneBad);
            if(x.unbound || x.claimed) {
                const auto pos=std::strlen(extra);
                std::snprintf(extra+pos,sizeof(extra)-pos," late=%u/%u",x.unbound,x.claimed);
            }
#endif
            const int n=std::snprintf(batch+used,sizeof(batch)-used,
                "tick=%llu sky_start epoch=%llu mode=%u pending=%u published=%u pose=%u/%u "
                "src=%u phase=%u mask=%u/%u drop=%u/%u plans=%u "
                "queue=%u tag=%u match=%u reject=%u rot=%u flat=%u single=%u bad=%u "
                "fixed=%u eyes=%u left=%08x right=%08x restore=%u sig=%08x/%08x keep=%u veto=%x "
                "eligible=%u direct=%u defer=%u hold=%u failure=%u hr=%08x build=%.16s%s\r\n",
                static_cast<unsigned long long>(tick),static_cast<unsigned long long>(epoch),
                mode,pending,x.published,framePose,x.pose,x.sources,x.phases,
                x.in,x.out,x.dropIn,x.dropOut,x.plans,x.queued,x.tags,x.match,x.rejected,
                x.rot,x.flat,x.single,x.bad,x.fixed,x.attempted,x.left,x.right,x.restored,
                x.sourceKey,x.routeKey,x.skyKeeps,x.skyVeto,eligible?1u:0u,direct?1u:0u,deferred?1u:0u,
                held?1u:0u,reason,hr,build,extra);
            if(n>0 && static_cast<std::size_t>(n)<sizeof(batch)-used) {
                used+=static_cast<std::size_t>(n);
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
                if(flatWindow)notes.Queue(used,x.why,x.wvp);
#endif
            }
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
            FinishLate(tick,epoch,mode,build,flush);
#endif
            x={};
            const unsigned logged=startup ? ++frames : (terminal ? ++terminalRows : ++lateRows);
            if((logged%8u)==0u || (!startup && !lateBurst && lateTick%240u==8u)) {
#if defined(OUTRUN_VR_R26_HUD_COMPARE)
                notes.Attach(batch,used);
                FlushLate(flush);
#endif
                if(used)flush(batch,used);
                used=0;
            }
        }
    };
    inline thread_local StartEvidence StartTrace{};
}
