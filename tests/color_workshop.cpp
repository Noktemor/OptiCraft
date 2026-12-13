#include "physics/Falling_Blocks.h"
#include <cassert>
#include <map>
#include <vector>
using B=Block_Types;

int main(){
    using Cell=Falling_Blocks::Cell;
    static constexpr auto absent=glm::ivec3(100,0,0);
    auto index=[](glm::ivec3 p){return std::array{p.x,p.y,p.z};};
    for(unsigned color=0;color<16;++color){
        const auto powder=static_cast<B>(Color_Workshop::powder_first+color);
        const auto concrete=static_cast<B>(Color_Workshop::concrete_first+color);
        assert(Color_Workshop::hardened(powder)==concrete&&!Color_Workshop::powder(concrete));
        for(int variant=0;variant<7;++variant){
            Falling_Blocks f;
            std::map<std::array<int,3>,Cell> field;
            const glm::ivec3 p(0,50,0),below(0,49,0),side(1,50,0);
            field[index(p)]={variant==6?B::Gravel:powder,0};
            field[index(below)]={variant==1||variant==6?B::Water:variant==2?B::Air:B::Stone,4};
            if(variant==0||variant==3||variant==4)field[index(side)]={variant==4?B::Lava:B::Water,7};
            if(variant==5)field[index(p+glm::ivec3(1,0,1))]={B::Water,0};
            f.notify(p);
            auto read=[&](glm::ivec3 at)->std::optional<Cell>{
                if(variant==3&&at==side)return std::nullopt;
                auto it=field.find(index(at));
                return it==field.end()?Cell{}:it->second;
            };
            auto move=[&](glm::ivec3 from,glm::ivec3 to,Cell falling,Cell){
                field[index(to)]=falling;field[index(from)]={};
                return true;
            };
            auto harden=[&](glm::ivec3 at,B block){field[index(at)]={block,0};return true;};
            (void)f.tick(absent,read,move,harden);
            if(variant==0)assert(field[index(p)].type==concrete);
            else if(variant==1)assert(field[index(below)].type==concrete&&field[index(p)].type==B::Air);
            else if(variant==2)assert(field[index(below)].type==powder);
            else if(variant==6)assert(field[index(below)].type==B::Gravel);
            else assert(field[index(p)].type==powder);
        }
    }
    assert(Color_Workshop::hardened(B::Dirt)==B::Dirt);

    for(int variant=0;variant<6;++variant){
        Falling_Blocks f;
        std::map<std::array<int,3>,Cell> field;
        const glm::ivec3 start(0,56,0),dest(0,51,0),floor(0,50,0);
        const auto wool=B::White_Wool;
        field[index(floor)]={variant==2?wool:B::Stone,0};
        if(variant==3)field[index(dest)]={B::Water,0};
        const auto material=variant==3?static_cast<B>(Color_Workshop::powder_first):B::Sand;
        const auto source=variant==5?dest:start;
        field[index(source)]={material,0};
        bool has_floor=variant!=1;
        int writes=0;
        bool reject_next=variant==4;
        std::vector<std::pair<glm::ivec3,B>> landings;
        auto read=[&](glm::ivec3 p)->std::optional<Cell>{
            if(!has_floor&&p==floor)return std::nullopt;
            const auto it=field.find(index(p));
            return it==field.end()?Cell{}:it->second;
        };
        auto move=[&](glm::ivec3 from,glm::ivec3 to,Cell falling,Cell){
            if(reject_next&&from.y==53){reject_next=false;return false;}
            ++writes;field[index(from)]={};field[index(to)]=falling;return true;
        };
        auto harden=[&](glm::ivec3 p,B block){field[index(p)]={block,0};return true;};
        auto step=[&]{
            return f.tick(absent,read,move,harden,[](glm::ivec3,Cell){return false;},
                [&](glm::ivec3 p,Cell support){landings.emplace_back(p,support.type);});
        };
        f.notify(source);
        for(int tick=0;tick<5;++tick){step();assert(landings.empty());}
        if(variant==1){
            for(int tick=0;tick<10;++tick){step();assert(landings.empty());}
            has_floor=true;
        }
        for(int tick=0;tick<15;++tick)step();
        if(variant==3||variant==5)assert(landings.empty());
        else{
            assert(landings.size()==1 && landings.front().first==dest);
            assert(landings.front().second==(variant==2?wool:B::Stone));
            assert(writes==5);
        }
        assert(variant!=4||!reject_next);
    }
}
