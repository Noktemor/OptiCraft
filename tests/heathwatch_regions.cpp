#include "world/structures/Temple_Regions.h"
#include <cassert>
#include <cstdint>
#include <climits>

int main(){
    using namespace Temple_Regions;
    int sites=0,negatives=0;
    for(uint32_t seed:{0u,1u,95u,96u,0xffffffffu})
        for(int z=-90;z<=90;++z)for(int x=-90;x<=90;++x){
            if(!heathwatch_candidate(seed,x,z)){
                assert(!heathwatch_site(seed,x,z,77,63));
                continue;
            }
            assert(!candidate(seed,x,z)&&!extra_candidate(seed,x,z));
            assert(!heathwatch_site(seed,x,z,69,63)&&!heathwatch_site(seed,x,z,221,63));
            const auto p=heathwatch_site(seed,x,z,77,63);
            assert(p&&p->y==72&&!p->ruin);
            assert(floor_div(p->x+heathwatch_min_x,cell_size)==x);
            assert(floor_div(p->x+heathwatch_max_x,cell_size)==x);
            assert(floor_div(p->z+heathwatch_min_z,cell_size)==z);
            assert(floor_div(p->z+heathwatch_max_z,cell_size)==z);
            assert(!site(seed,x,z,77,63)&&!site(seed,x,z,77,63,true));
            const auto again=heathwatch_site(seed,x,z,77,63);
            assert(again&&again->layout_seed==p->layout_seed&&again->x==p->x&&again->z==p->z);
            ++sites;
            if(x<0&&z<0)++negatives;
        }
    assert(sites>54000&&sites<60000&&negatives>12500);
    assert(!heathwatch_site(96,INT_MIN,0,77,63)&&!heathwatch_site(96,0,INT_MAX,77,63));
}
