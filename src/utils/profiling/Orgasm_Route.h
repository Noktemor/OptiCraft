#pragma once
#include "utils/profiling/Mesh_Trace.h"
#include <algorithm>
#include <cmath>
#include <string_view>

namespace Orgasm_Trace {
// Test-only path in the runner's scratch world. Recompute from elapsed
// simulation time instead of accumulating position error at every substep.
class Route {
    double elapsed=0;
    static constexpr double warmup=3, leg=6, speed=300;
    unsigned phase=0;
public:
    static bool enabled() noexcept {
        static const bool active=[]{
            const auto* flag=std::getenv("OPTICRAFT_ORGASM_ROUTE");
            return flag && std::string_view(flag)=="225" && Mesh_Trace::on() &&
                std::getenv("OPTICRAFT_EXIT_REQUEST") &&
                (std::getenv("OPTICRAFT_AUTOSTART") || std::getenv("OPTICRAFT_TEST_OPEN_WORLD"));
        }();
        return active;
    }
    template<class Vec>
    void step(double dt,Vec& pos,Vec& velocity) noexcept {
        if(std::isfinite(dt) && dt>0)elapsed+=dt;
        const auto t=std::clamp(elapsed-warmup,0.,2*leg);
        const double distance=speed*std::min(t,2*leg-t);
        pos=Vec{8.5f+float(distance),78.5f,8.5f};
        velocity=Vec{elapsed<warmup || t>=2*leg ? 0.f : (t<leg ? 300.f : -300.f),0.f,0.f};
        if(!phase && elapsed>=warmup){Mesh_Trace::event("oc_start",1800,300);phase=1;}
        if(phase==1 && t>=leg){Mesh_Trace::event("oc_turn",1800);phase=2;}
        if(phase==2 && t>=2*leg){Mesh_Trace::event("oc_end",3600);phase=3;}
        if(phase==3 && elapsed>=warmup+2*leg+2){Mesh_Trace::event("oc_stop");phase=4;}
        if(phase==1 || phase==2)
            Mesh_Trace::event("oc_step",std::llround(t*1000000),std::llround(pos.x*1000));
    }
};
}
