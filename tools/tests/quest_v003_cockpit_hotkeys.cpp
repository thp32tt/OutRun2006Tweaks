#include "src/vr/game/v003_cockpit_hotkeys.hpp"
#include <cassert>
#include <cmath>
#include <limits>
using namespace OutRunVR::CockpitKeys;
static auto run(InputState& s, unsigned keys=0, int view=0,
                bool native=false, bool eligible=true, bool scope=true, bool before=false) {
    return s.Update(keys,view,native,before,eligible,scope,false);
}
int main(){
    InputState s;
    assert(!run(s).advance);
    assert(run(s,Enter,0).advance);
    assert(!run(s,Enter,2,false,true,true,true).advance); // native edge must release
    assert(run(s,Enter,2).advance);
    assert(!run(s,Enter,1).advance); // hold, no new command
    assert(!run(s,0,1).advance);
    assert(run(s,Back,1).advance); // return to 0, not intermediate 2
    assert(!run(s,Back,0,false,true,true,true).advance);
    assert(!run(s,Back,0).advance);

    s={};
    run(s,0,2); assert(run(s,Enter,2).advance);
    run(s,0,1); assert(run(s,Back,1).advance);
    assert(!run(s,Back,0,false,true,true,true).advance);
    assert(run(s,Back,0).advance); // 1 -> 0 -> saved external 2
    assert(!run(s,Back,2).advance);

    s={};
    run(s,0,2); run(s,0,1,true); run(s,0,1);
    assert(run(s,Back,1).advance); // native F can enter cockpit too
    assert(!run(s,Back,0,true).advance); // physical F always wins
    assert(!run(s,Back,0).advance);

    s={};
    assert(!run(s,Enter,0,false,false).advance); // menu, pause, unfocused
    assert(!run(s,Enter,0).advance);            // no newly pressed when scope resumes
    run(s); assert(run(s,Enter,0).advance);
    for (int i=0;i<30;++i) assert(!run(s,Enter,0).advance); // no auto retry if game ignores
    run(s); assert(!run(s,Enter|Back,0).advance);
    run(s); assert(!run(s,Enter,28).advance); // native crash or special view
    run(s,0,2); assert(run(s,Enter,2).advance);
    run(s,0,1); s.Update(0,1,false,false,false,false,true);
    assert(!run(s,Back,1).advance); // no old race view after reset

    s={};
    auto o=run(s,SeatForward|SeatUp|SeatRight,1);
    assert(o.back==-1&&o.down==-1&&o.right==1 && !o.advance);
    o=run(s,SeatForward|SeatUp|SeatRight,1); assert(!o.back&&!o.down&&!o.right);
    run(s,0,0); assert(run(s,SeatForward,0).back==0);
    run(s,0,1); assert(run(s,SeatForward|SeatBack,1).back==0);
    run(s,0,1); assert(run(s,SeatLeft|SeatDown,1).right==-1);
    assert(Trim(1.19f,1,-1.2f,1.2f)==1.2f);
    assert(Trim(-1.19f,-1,-1.2f,1.2f)==-1.2f);
    assert(Trim(std::numeric_limits<float>::quiet_NaN(),1,-1.2f,1.2f)==0.02f);
}
