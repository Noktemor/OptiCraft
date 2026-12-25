#include "mobs/village/Guardian_Death_Loot.h"
#include <cassert>
#include <sstream>
#include <array>
int main(){
    using namespace Guardian_Death_Loot;
    std::array<int,3> iron{},flowers{};std::array<int,16> snow{};
    for(uint64_t id=1;id<=32768;++id){
        auto a=roll(31337,id,false),b=roll(31337,id,true);
        assert(a.iron>=3&&a.iron<=5&&a.flowers>=0&&a.flowers<=2&&a.snowballs==0);
        assert(b.iron==0&&b.flowers==0&&b.snowballs>=0&&b.snowballs<=15);
        ++iron[a.iron-3];++flowers[a.flowers];++snow[b.snowballs];
        auto again=roll(31337,id,false);assert(a.iron==again.iron&&a.flowers==again.flowers);
    }
    for(int n:iron)assert(n>10000&&n<12000);
    for(int n:flowers)assert(n>10000&&n<12000);
    for(int n:snow)assert(n>1700&&n<2400);
    Death d{41,true,-17.25f,240,8.5f};
    std::ostringstream out;write(out,d);
    std::istringstream row(out.str().substr(2));auto decoded=read(row,-64,319);
    assert(decoded&&decoded->id==d.id&&decoded->snow&&decoded->x==d.x&&decoded->y==d.y&&decoded->z==d.z);
    for(const char* line:{"0 0 1 1 1","18446744073709551615 0 1 1 1","42 2 1 1 1","42 1 1 400 1",
                          "42 1 1 -65 1","42 1 10000001 1 1","42 1 1 1 1 extra","42 1 nan 1 1","42 1 1 1"}){
        std::istringstream in(line);assert(!read(in,-64,319));
    }
}
