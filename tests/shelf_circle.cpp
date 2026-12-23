#include "world/enchanting/Shelf_Circle.h"
#include <array>
#include <cassert>
#include <cstdint>

int main(){
    using namespace Shelf_Circle;
    using Board=std::array<Cell,50>;
    const auto at=[](int x,int y,int z){return (z+2)*10+(x+2)*2+y;};
    const auto calculate=[&](const Board& b){
        int reads=0;
        auto n=scan([&](int x,int y,int z){
            assert(x>=-2&&x<=2&&z>=-2&&z<=2&&y>=0&&y<=1&&++reads<=48);
            return b[at(x,y,z)];
        });
        return n;
    };
    Board air;
    air.fill(Cell::Air);
    assert(calculate({}).mask==0 && calculate(air).active()==0);
    Board full=air;
    unsigned i=0;
    for(int z=-2;z<=2;++z) for(int x=-2;x<=2;++x) {
        if(std::max(x<0?-x:x,z<0?-z:z)!=2)continue;
        const int sx=(x>0)-(x<0),sz=(z>0)-(z<0);
        for(int y=0;y<2;++y){
            auto single=air;single[at(x,y,z)]=Cell::Shelf;
            const auto bit=std::uint32_t{1}<<i++;
            assert(calculate(single).mask==bit && calculate(single).active()==1);
            for(int gy=0;gy<2;++gy)for(auto obstacle:{Cell::Unavailable,Cell::Obstruction,Cell::Shelf}){
                auto blocked=single;blocked[at(sx,gy,sz)]=obstacle;
                assert(calculate(blocked).mask==0);
                blocked=single;blocked[at(-sx,gy,-sz)]=obstacle;
                assert(calculate(blocked).mask==bit);
            }
            single[at(x,y,z)]=Cell::Unavailable;
            assert(calculate(single).mask==0);
            full[at(x,y,z)]=Cell::Shelf;
        }
    }
    assert(calculate(full).mask==0xffffffffu&&calculate(full).active()==15);
    static_assert(Snapshot{0}.active()==0);
    static_assert(Snapshot{0x1f}.rank_bonus()==1&&Snapshot{0x1f}.requirement_discount()==1);
    static_assert(Snapshot{0x3ff}.rank_bonus()==2&&Snapshot{0x3ff}.requirement_discount()==3);
    static_assert(Snapshot{0xffff}.rank_bonus()==3&&Snapshot{0xffff}.requirement_discount()==5);
    static_assert(Snapshot{0x3fffffff}!=Snapshot{0xbfffffff});
}
