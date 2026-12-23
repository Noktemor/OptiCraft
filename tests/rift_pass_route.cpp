#include "world/structures/Rift_Pass_Route.h"
#include "world/structures/Rift_Pass_Cache.h"
#include "world/blocks/Block_Shapes.h"
#include "utils/configs/Config_Player.h"
#include <cassert>
#include <iostream>
#include <set>

using namespace Rift_Pass_Route;

// Only shape_boxes is used in this test, not the copper shape registry.
Block_Registry::Block_Registry()=default;
Block_Registry& Block_Registry::get_instance(){std::abort();}
const Block_Properties& Block_Registry::get_properties(Block_Types)const{std::abort();}

class Passage_Scene {
    const Plan& p_;
    std::map<Point,Cell> cells_;
    bool hits(glm::vec3 feet)const{
        constexpr float k=Config::player_width/2.f-.0002f,eps=.0001f;
        const auto a=feet-glm::vec3(k,-eps,k),b=feet+glm::vec3(k,Config::player_height-eps,k);
        const auto l=glm::ivec3(glm::floor(a)),r=glm::ivec3(glm::floor(b));
        for(int x=l.x;x<=r.x;++x)for(int y=l.y;y<=r.y;++y)for(int z=l.z;z<=r.z;++z){
            const auto i=cells_.find({x,y,z});if(i==cells_.end())continue;
            const auto& c=i->second;const glm::vec3 cell{x,y,z};
            Shape_Box boxes[16];int cnt=1;
            boxes[0]={glm::vec3(0),glm::vec3(1)};
            if(c.type==stair)cnt=shape_boxes(Block_Shape::Stairs,c.meta,boxes);
            if(c.type==wall)cnt=shape_boxes(Block_Shape::Wall,0,boxes);
            for(int n=0;n<cnt;++n)
                if(glm::all(glm::greaterThan(b,cell+boxes[n].lo+glm::vec3(eps)))&&
                   glm::all(glm::lessThan(a,cell+boxes[n].hi-glm::vec3(eps))))return true;
        }
        return false;
    }
public:
    glm::vec3 feet;
    explicit Passage_Scene(const Plan& p):p_(p){
        for(const auto& c:p.cells)assert(cells_.emplace(c.p,c).second);
        const auto& f=p_.frame;const auto a=f.map(f.from(),f.ground_a+1);
        feet={a[0]+.5f,float(a[1]),a[2]+.5f};
    }
    void travel(int target){
        const auto f=p_.frame;
        for(int n=0;n<800;++n){
            assert(!hits(feet)&&hits(feet-glm::vec3(0,.05f,0)));
            const float u=f.x_axis?feet.x:feet.z,d=target+.5f-u;
            if(std::abs(d)<.0001f)return;
            const float step=std::clamp(d,-.0625f,.0625f),sy=Config::player_step_height;
            auto to=feet+glm::vec3(f.x_axis?step:0.f,0.f,f.x_axis?0.f:step);
            if(hits(to))to.y+=sy;
            assert(!hits(to));
            if(!hits(to-glm::vec3(0,.05f,0)))to.y-=sy;
            feet=to;
        }
        assert(false);
    }
};

int main(){
    const auto sample=[](int x,int z)->Column{
        const auto inside=[&](int cx,int cz,int r){return (x-cx)*(x-cx)+(z-cz)*(z-cz)<r*r;};
        const bool land=inside(1018,1213,34)||inside(1017,1304,49);
        return land?Column{Column::Ground,66}:Column{Column::Void,0};
    };
    const auto empty=[](Point){return true;};
    const auto plan=find(31337,4,5,sample,empty);
    assert(plan&&!plan->cells.empty()&&!plan->frame.x_axis);
    assert((plan->cells==find(31337,4,5,sample,empty)->cells));
    assert(!find(31337,4,5,sample,[](Point){return false;}));
    assert(!find(31337,4,5,[](int,int){return Column{Column::Void,0};},empty));
    assert(!find(31337,4,5,[](int,int){return Column{Column::Ground,66};},empty));
    assert(!find(31337,4,5,[&](int x,int z){
        if(z>=1252)return Column{Column::Occupied,66};return sample(x,z);
    },empty));
    assert(!find(31337,INT32_MAX,INT32_MIN,sample,empty));

    unsigned tested=0;
    for(bool axis:{false,true})for(int d=-4;d<=4;++d)for(int gap:{3,8,12}){
        Frame f{axis,730,2110,2111+gap,65,65+d,65+d};
        const auto p=make_plan(f);assert(!p.cells.empty());
        unsigned chests=0;std::set<Point> places;unsigned deck_walls=0;
        for(const auto& c:p.cells){
            assert(places.insert(c.p).second);
            assert(c.type!=B::Air&&c.type!=B::Lava&&c.type!=B::Water);
            if(c.type==B::Chest){assert(c.p==p.cache());++chests;}
            if(c.type==wall)++deck_walls;
            assert(c.p[1]>=min_y&&c.p[1]<=max_y);
        }
        assert(chests==1&&deck_walls==unsigned((f.to()-f.from()-1)*2));
        Passage_Scene s(p);
        s.travel(f.to());assert(s.feet.y==float(f.ground_b+1));
        s.travel(f.from());assert(s.feet.y==float(f.ground_a+1));
        ++tested;
    }
    assert(make_plan(Frame{true,0,0,14,65,65,65}).cells.empty());
    auto e=Block_Entity::make(Block_Entity_Type::Chest);
    Rift_Pass_Cache::fill(e);
    assert(e.slots[4].type==k_signed_book&&e.slots[4].book&&Player_Book::valid(*e.slots[4].book,true));
    const auto log=Player_Book::decode(*e.slots[4].book);
    assert(log&&log->pages.size()==2);
    for(const auto& page:log->pages){
        unsigned glyphs=0;
        for(unsigned char c:page){
            if(c=='\n'){assert(glyphs<=28);glyphs=0;}
            else if((c&0xc0u)!=0x80u)++glyphs;
        }
        assert(glyphs<=28);
    }
    assert(e.slots[13].type==B::Wind_Capsule&&e.slots[13].count==2);
    assert(e.slots[22].type==B::Glow_Shard&&e.slots[22].count==3);
    e.slots[4]={};Rift_Pass_Cache::fill(e);assert(e.slots[4].is_empty());
    std::cout<<"PASS "<<tested<<" protected crossings with actual stair boxes and no jumping, two ground shores, untouched occupied/old terrain checks, signed log validity\n";
}
