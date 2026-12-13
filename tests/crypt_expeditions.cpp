#include "core/game/Crypt_Expeditions.h"
#include "world/structures/Dungeon_Layout.h"
#include "hud/Crypt_Menu.h"
#include <cassert>
#include <limits>
#include <sstream>

using namespace Crypt_Expeditions;
int main(){
    for(const auto [w,h]:std::array<std::pair<int,int>,4>{{{320,200},{800,600},{1024,720},{3440,1440}}}){
        const auto layout=Crypt_Menu::Layout::fit(w,h);
        assert(layout.x>=0&&layout.y>=0&&layout.x+352*layout.s<=w&&layout.y+206*layout.s<=h);
        for(int i=0;i<6;++i){
            assert(layout.hit(layout.bx(i)+52*layout.s,layout.by(i)+11*layout.s)==i);
            assert(layout.hit(layout.bx(i)+107*layout.s,layout.by(i)+11*layout.s)==-1);
        }
        assert(layout.hit(0,0)==-1);
    }
    for(unsigned seed=0;seed<300;++seed){
        auto d=make_dungeon_layout(seed);
        assert(d.rooms.size()>=5&&d.connections.size()+1==d.rooms.size());
        assert(d.spawner.type==Block_Types::Dungeon_Spawner);
        Route r{{-1,0},{-150,65,150},{},{-256+d.spawner.x,24,d.spawner.z}};
        for(int i=0;i<3;++i){
            const auto s=d.signal_stations[i];
            assert(s.y==1);
            auto block_at=[&](int x,int y,int z){
                for(auto it=d.blocks.rbegin();it!=d.blocks.rend();++it)
                    if(it->x==x&&it->y==y&&it->z==z)return it->type;
                return Block_Types::Dirt;
            };
            assert(block_at(s.x,0,s.z)==Block_Types::Obsidian);
            assert(block_at(s.x,1,s.z)==Block_Types::Air&&block_at(s.x,2,s.z)==Block_Types::Air);
            r.stations[i]={-256+s.x,24,s.z};
        }
        assert(valid(r));
        auto invalid=r;invalid.stations[0]=invalid.stations[1];assert(!valid(invalid));
        invalid=r;invalid.site[0]=std::numeric_limits<int>::min();assert(!valid(invalid));
        Ledger l;
        assert(l.start(r,true)&&l.dirty()&&!l.start(r,true));
        assert(!l.light(0,r.camp,true)&&!l.light(0,r.stations[0],false));
        assert(l.light(1,r.stations[1],true)&&!l.light(1,r.stations[1],true));
        assert(!l.seal(r.spawner,true)&&!l.report(r.camp));
        std::stringstream snap;
        l.write(snap);Ledger loaded;assert(loaded.read(snap)&&!loaded.dirty());
        assert(loaded.active()->route==r&&loaded.active()->lit==2);
        for(unsigned i:{0u,2u})assert(loaded.light(i,r.stations[i],true));
        assert(!loaded.seal(r.spawner,false)&&!loaded.seal(r.camp,true));
        assert(loaded.seal(r.spawner,true)&&!loaded.report(r.spawner));
        if(seed&1u)loaded.use_creative();
        assert(loaded.report(r.camp)==((seed&1u)?0:24));
        assert(!loaded.report(r.camp)&&loaded.surveyed(r.site)&&!loaded.start(r,true));
        std::stringstream completed;
        loaded.write(completed);Ledger rebooted;assert(rebooted.read(completed)&&rebooted.completed()==1);
        assert(!rebooted.start(r,true));
    }
    for(const std::string broken:{"OPTICRAFT_CRYPTS 0 0 0","OPTICRAFT_CRYPTS 1 257 0","OPTICRAFT_CRYPTS 1 2 0 1 2 1 2","OPTICRAFT_CRYPTS 1 0 0 !","OPTICRAFT_CRYPTS 1 0 1 0 0 3 1 1"}){
        std::istringstream in(broken);Ledger l;assert(!l.read(in)&&!l.active()&&!l.dirty());
    }
}
