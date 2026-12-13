#include "mobs/Knight_Visual_Fit.h"
#include <cassert>
#include <initializer_list>
#include <utility>
#include <limits>

int main(){
    using Knight_Visual_Fit::from_idle_bounds;
    for(const auto& b : {std::pair{.008f,3.35f},std::pair{-.1f,1.4f},std::pair{.5f,7.5f}}){
        const auto m=from_idle_bounds(b.first,b.second,7.f);
        assert(m&&std::abs(m->scale*b.first+m->origin_y)<1e-5f);
        assert(std::abs(m->scale*b.second+m->origin_y-7.f)<1e-5f);
    }
    assert(!from_idle_bounds(1.f,1.f,7.f));
    assert(!from_idle_bounds(1.f,.5f,7.f));
    assert(!from_idle_bounds(0.f,2.f,0.f));
    assert(!from_idle_bounds(0.f,std::numeric_limits<float>::infinity(),7.f));
}
