#include "world/portals/Portal_Transit.h"

#include <cassert>
#include <sstream>
#include <iostream>

static std::string snapshot(const Portal_Transit& portal, const char* dimension) {
    std::ostringstream out;
    portal.write(out, dimension);
    return out.str();
}
static void restore(Portal_Transit& portal, const std::string& bytes, const char* dimension) {
    std::istringstream in(bytes);
    assert(portal.read(in, dimension));
}

int main() {
    Portal_Transit before;
    before.begin_arrival(true);
    const glm::ivec3 anchor{12,42,-16}, center{8,43,-12};
    before.queue_return({anchor,true,false},center);
    before.queue_command({{99,50,99},false,false});
    before.landed();
    assert(!before.build_due(.4f));
    auto saved = snapshot(before, "nether");

    Portal_Transit after;
    restore(after, saved, "nether");
    assert(after.landing() && !after.can_enter() && !after.command());
    assert(after.arrival() && after.arrival()->stage == Portal_Transit::Arrival_Stage::Build_Return);
    assert(after.arrival()->site.origin == anchor && after.arrival()->search_origin == center);
    assert(after.arrival()->site.along_z && !after.arrival()->site.end_portal);
    after.landed();
    assert(after.build_due(1.f)); // условно необходимый чанк ещё не пришёл
    assert(after.arrival());
    assert(!after.build_due(.25f));
    assert(after.build_due(.25f));
    after.finish_arrival_work();

    const auto finished = snapshot(after, "nether");
    restore(after, finished, "nether");
    assert(!after.arrival() && !after.build_due(5.f));
    assert(!after.can_enter()); // рестарт внутри только что использованного портала
    after.outside_portal();
    assert(after.can_enter());

    before.begin_arrival(true, Portal_Transit::Site{{8,60,8},false,true});
    auto verify = snapshot(before, "end");
    restore(after, verify, "end");
    assert(after.arrival()->stage == Portal_Transit::Arrival_Stage::Verify_Exit);
    assert(after.arrival()->site.end_portal);
    assert(!after.build_due(5.f));

    for (const auto* bytes : {"OCPORTAL2 \"end\" 1 0\n",
                              "OCPORTAL1 \"nether\" 1 0\n",
                              "OCPORTAL1 \"end\" 2 0\n",
                              "OCPORTAL1 \"end\" 1 2 12 42 -16 1 0 8 43\n",
                              "OCPORTAL1 \"end\" 1 2 12 99999 -16 1 0 8 43 -12\n",
                              "OCPORTAL1 \"end\" 1 0 junk\n"}) {
        std::istringstream in(bytes);
        assert(!after.read(in,"end"));
        assert(snapshot(after,"end")==verify);
    }
    std::cout << "PASS arrival restart: pending build, retry, exactly one completed intent, linked verification, invalid record\n";
}
