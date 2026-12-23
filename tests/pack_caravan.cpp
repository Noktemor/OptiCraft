#ifdef NDEBUG
#undef NDEBUG
#endif
#include "entities/animals/Pack_Caravan.h"
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <optional>
#include <source_location>

using namespace Pack_Caravan;
static glm::vec3 p(float x,float z,float y=64.f){return {x,y,z};}
static bool equal(glm::vec3 a,glm::vec3 b){return glm::length(a-b)<.0001f;}
static void expected(std::optional<glm::vec3> t,glm::vec3 want,std::source_location from=std::source_location::current()){if(!t||!equal(*t,want)){std::cerr<<"line "<<from.line()<<" want "<<want.x<<","<<want.y<<","<<want.z;if(t)std::cerr<<" got "<<t->x<<","<<t->y<<","<<t->z;std::cerr<<"\n";assert(false);}}

static void rotated_corner(unsigned rotation){
    const auto turn=[&](float a,float b){
        for(unsigned i=0;i<rotation;++i){const float old=a;a=-b;b=old;}
        return p(a,b);
    };
    Trail link;
    const std::array<std::pair<float,float>,12> route{{
        {0,0},{0,-1},{0,-2},{0,-3},{1,-3},{2,-3},
        {3,-3},{3,-2},{3,-1},{3,0},{2,0},{1,0}}};
    for(auto [x,z]:route)assert(link.sample(turn(x,z)));
    assert(link.size()==route.size());
    const auto lead=turn(1,0);
    // Straight-line separation is only one block across the fold. The
    // requested first waypoint is still at the beginning of the route.
    const auto on_origin=turn(0,0);
    expected(link.target(on_origin,lead),turn(0,-1));
    for(unsigned i=1;i<=7;++i){
        const auto at=route[i],next=route[i+1];
        expected(link.target(turn(at.first,at.second),lead),turn(next.first,next.second));
        assert(link.size()==route.size()-i-1);
    }
    expected(link.target(turn(3,-1),lead),turn(3,-.3f));
    assert(!link.target(turn(3,-.3f),lead));
    assert(!link.target(turn(3,-.2f),lead));
}
int main(){
    static_assert(default_limit==4&&max_members==6&&join_distance==7.f&&break_distance==14.f&&trail_capacity==32);
    static_assert(clamp_limit(-91)==2&&clamp_limit(2)==2&&clamp_limit(4)==4&&clamp_limit(6)==6&&clamp_limit(100)==6);
    for(unsigned i=0;i<4;++i)rotated_corner(i); // N/E/S/W
    {
        Trail t;
        assert(!t.target(p(0,0),p(4,0)));
        assert(t.sample(p(0,0)));
        assert(!t.target(p(-2.3f,0),p(0,0)));
        assert(!t.target(p(-2.6f,0),p(0,0)));
        expected(t.target(p(-2.8f,0),p(0,0)),p(-2.3f,0));
        expected(t.target(p(-2.5f,0),p(0,0)),p(-2.3f,0)); // continue below admit spacing
        assert(!t.target(p(-2.3f,0),p(0,0)));
        assert(!t.target(p(-2.5f,0),p(0,0))); // no restart until admit
        for(int i=0;i<1000;++i)assert(t.sample(p(i%2==0?.03f:-.03f,.02f)));
        assert(t.size()==1&&!t.target(p(-2.3f,0),p(-.03f,.02f)));
    }
    {
        Trail t;
        assert(t.sample(p(0,0))&&t.sample(p(.3f,0))&&t.sample(p(.6f,0))&&t.sample(p(.6f,.25f)));
        assert(t.size()==2); // turn captured even before the normal cadence threshold
        assert(t.sample(p(.6f,1.25f))&&t.sample(p(.6f,2.25f))&&t.sample(p(.6f,3.25f)));
        expected(t.target(p(0,0),p(.6f,3.25f)),p(.6f,0));
        expected(t.target(p(.6f,0),p(.6f,3.25f)),p(.6f,.95f));
    }
    {
        Trail t;
        const auto invalid=std::numeric_limits<float>::infinity();
        const auto nan=std::numeric_limits<float>::quiet_NaN();
        assert(!t.sample(p(invalid,0))&&!t.sample(p(0,0,nan))&&!t.size());
        assert(t.sample(p(0,0))&&t.sample(p(1,0)));
        assert(!t.sample(p(1,0,68.f))&&!t.sample(p(-20,0))&&t.size()==2);
        assert(!t.target(p(nan,0),p(1,0))&&!t.target(p(1,0),p(100,0))&&t.size()==2);
        expected(t.target(p(-3,0),p(1,0)),p(-1.3f,0));
        t.clear();assert(!t.size()&&!t.target(p(-3,0),p(1,0)));
        assert(t.sample(p(100,100)));expected(t.target(p(97,100),p(100,100)),p(97.7f,100));
    }
    {
        Trail t;
        for(unsigned i=0;i<trail_capacity;++i)assert(t.sample(p(float(i),0)));
        assert(t.size()==trail_capacity);
        assert(t.sample(p(31.1f,0))); // no new breadcrumb needed
        assert(!t.sample(p(32,0))&&t.size()==trail_capacity);
        const auto lead=p(31.1f,0);
        expected(t.target(p(-3,0),lead),p(0,0));    // overflow did not evict the oldest
        expected(t.target(p(0,0),lead),p(1,0));     // one reached point releases a slot
        assert(t.sample(p(32,0))&&t.size()==trail_capacity);
        for(unsigned i=1;i<=100;++i){ // force several ring wraps
            const auto before=p(float(i+31),0);
            expected(t.target(p(float(i),0),before),p(float(i+1),0));
            assert(t.sample(p(float(i+32),0))&&t.size()==trail_capacity);
        }
    }
    {
        // Similar XZ on different heights is not a reached breadcrumb.
        Trail t;
        assert(t.sample(p(0,0,64.f))&&t.sample(p(1,0,65.f))&&t.sample(p(2,0,66.f))&&
               t.sample(p(3,0,66.f)));
        expected(t.target(p(0,0,63.f),p(3,0,66.f)),p(0,0,64.f));
        assert(t.size()==4);
        expected(t.target(p(0,0,64.f),p(3,0,66.f)),p(1,0,65.f));
        assert(t.size()==3);
    }
    std::cout<<"PASS four-direction FIFO corners and hairpins, hysteresis/stop, jitter and elevation, strict malformed and no-eviction overflow, 100 ring wraps/advances.\n";
}
