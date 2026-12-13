#include "world/blocks/Banner_Rules.h"
#include "world/blocks/Block_Shapes.h"
#include "physics/Falling_Blocks.h"
#include <cassert>
Block_Registry::Block_Registry()=default;
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types)const{static Block_Properties p;return p;}

int main(){
    using B=Block_Types;
    using S=Block_Shape;
    constexpr auto banner=static_cast<B>(Banner_Rules::first);
    static_assert(Banner_Rules::is_banner(banner)&&Banner_Rules::is_banner(static_cast<B>(923)));
    static_assert(!Banner_Rules::is_banner(B::Rift_Coffer)&&!Banner_Rules::is_banner(static_cast<B>(924)));
    const glm::ivec3 normal[4]={{0,0,-1},{1,0,0},{0,0,1},{-1,0,0}};
    for(unsigned i=0;i<4;++i){
        auto floor=Banner_Rules::attach({0,1,0},i,true);
        auto wall=Banner_Rules::attach(normal[i],0,true);
        assert(floor&&*floor==i&&wall&&*wall==(i|4));
        assert(Banner_Rules::support(*wall)==-normal[i]);
        Shape_Box ground[16],side[16];
        assert(shape_boxes(S::Banner,*floor,ground)==3);
        assert(shape_boxes(S::Banner,*wall,side)==3);
        const unsigned axis=i&1?0:2;
        const bool toward_positive=i==1||i==2;
        assert(side[0].hi[axis]-side[0].lo[axis]==2.f/64);
        assert(toward_positive?side[2].lo[axis]==0.f:side[2].hi[axis]==1.f);
        assert(ground[2].lo.y==0.f&&ground[2].hi.y==ground[0].lo.y);
        for(const auto& boxes:{ground,side})for(int j=0;j<3;++j)for(int k=0;k<3;++k)
            assert(boxes[j].lo[k]>=0&&boxes[j].lo[k]<boxes[j].hi[k]&&boxes[j].hi[k]<=1.f);
    }
    assert(!Banner_Rules::attach({0,-1,0},0,true));
    assert(!Banner_Rules::attach({0,1,0},0,false));

    Falling_Blocks falling;falling.notify({0,80,0});
    bool armed=true,detached=false;
    const auto read=[&](glm::ivec3 p)->std::optional<Falling_Blocks::Cell>{
        if(p==glm::ivec3(0,80,0)&&armed)return Falling_Blocks::Cell{banner,0};
        return {};
    };
    falling.tick({0,80,0},read,[](auto...){return false;},[](auto...){return false;},
        [&](auto,auto cell){detached=cell.type==banner;armed=false;return true;});
    assert(detached&&!armed);
}
