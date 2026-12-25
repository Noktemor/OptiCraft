#include "entities/player/Absorption_Buffer.h"
#include "entities/player/Golden_Food.h"
#include "entities/player/Peaceful_Recovery.h"
#include "core/game/Difficulty_Rules.h"
#include "world/structures/Temple_Loot.h"
#include "world/structures/Rift_Loot.h"
#include <cassert>
#include <limits>
int main(){
    using namespace Difficulty_Rules;
    static_assert(parse("peaceful")==peaceful&&parse("0")==peaceful&&parse("1")==easy&&parse("2")==normal&&parse("3")==hard);
    static_assert(!parse("4")&&!parse("no")&&next(hard)==peaceful&&next(peaceful)==easy&&next(easy)==normal&&next(normal)==hard);
    static_assert(clamp(-50)==peaceful&&clamp(50)==hard);
    static_assert(starvation_floor(easy)==10&&starvation_floor(normal)==1&&starvation_floor(hard)==0);
    for(int raw=0;raw<=64;++raw){
        assert(hostile_damage(raw,peaceful)==0&&hostile_damage(raw,normal)==raw);
        assert(hostile_damage(raw,easy)==std::min(raw,raw/2+1)&&hostile_damage(raw,hard)==raw+raw/2);
    }
    Peaceful_Recovery::State recovery;int food=0,health=0;
    for(int i=0;i<20;++i){const auto d=recovery.step(.05f,20-food,20-health);food+=d.food;health+=d.health;}
    assert(food==2&&health==1);
    const auto none=recovery.step(30.f,0,0);assert(none.food==0&&none.health==0);
    const auto capped=recovery.step(30.f,3,1);assert(capped.food==3&&capped.health==1);
    recovery.reset();assert(recovery.step(.05f,4,4).food==0);
    using B=Block_Types;
    static_assert(Golden_Food::can_eat_when_full(B::Golden_Apple));
    static_assert(Golden_Food::can_eat_when_full(B::Enchanted_Golden_Apple));
    static_assert(!Golden_Food::can_eat_when_full(B::Apple));
    Absorption_Buffer a;
    assert(a.encode()==0&&a.pass_damage(7)==7&&a.pass_damage(-5)==0);
    a.grant(false); assert(a.points==4&&!a.enhanced&&a.ticks_left==2400);
    assert(a.pass_damage(3)==0&&a.points==1);
    a.tick();const auto saved=a.encode();
    a=Absorption_Buffer::decode(saved);
    assert(a.points==1&&a.ticks_left==2399&&a.pass_damage(3)==2&&a.points==0);
    a.grant(false);assert(a.points==4);
    a.grant(true);assert(a.points==16&&a.enhanced&&a.pass_damage(14)==0&&a.points==2);
    a.tick();const auto strong=a.encode();a.grant(false);assert(a.encode()==strong);
    assert(a.pass_damage(2)==0&&a.points==0);a.grant(false);assert(a.points==0&&a.enhanced);
    for (unsigned i=0;i<2399;++i)a.tick();
    assert(a.encode()==0&&!a.enhanced);
    a.grant(false);assert(a.points==4);
    assert(Absorption_Buffer::decode(std::numeric_limits<uint32_t>::max()).encode()==0);
    assert(Absorption_Buffer::decode((2200u<<6)|5u).encode()==0);
    assert(Absorption_Buffer::decode((2200u<<6)|32u|17u).encode()==0);
    assert(Absorption_Buffer::decode(3u).encode()==0);
    int rare=0;
    for(unsigned seed=0;seed<1200;++seed){
        Block_Entity loot;loot.type=Block_Entity_Type::Chest;loot.slots.resize(Block_Entity_Slots::chest);
        Temple_Loot::fill(loot,seed,-96,65,100);
        unsigned food=0,other=0;
        for(const auto& s:loot.slots){
            if(s.type==B::Enchanted_Golden_Apple){assert(s.count==1);++food;}
            else if(!s.is_empty())++other;
        }
        assert(food<=1&&other>=4&&other<=8);
        rare+=food;
    }
    assert(rare>70&&rare<165);
    int charms=0;
    for(unsigned seed=0;seed<1200;++seed)for(unsigned kind=1;kind<=4;++kind){
        auto cache=Block_Entity::make(Block_Entity_Type::Chest);
        Rift_Loot::fill(cache,seed,-1477,1222,kind);
        unsigned charms_in_cache=0,supplies=0;
        for(const auto& item:cache.slots){
            if(item.type==k_life_charm_item){assert(item.count==1);++charms_in_cache;}
            else if(!item.is_empty())++supplies;
        }
        assert(supplies==4&&charms_in_cache<=(kind==4?1u:0u));
        charms+=charms_in_cache;
    }
    assert(charms>245&&charms<355);
}
