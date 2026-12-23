#include "world/structures/Bastion_Foundry.h"
#include "world/blocks/Block_Shapes.h"
#include "utils/configs/Config_Player.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <set>

using namespace Bastion_Foundry;

// Block_Shapes.cpp also contains the independent copper topology helper.
// This route test uses only shape_boxes; any accidental registry call fails.
Block_Registry::Block_Registry()=default;
Block_Registry& Block_Registry::get_instance(){std::abort();}
const Block_Properties& Block_Registry::get_properties(Block_Types)const{std::abort();}

class Floor_Scene {
    const Plan& p_;
    Nether_Structures::Site old_{0,80,0,192,Nether_Structures::Kind::Bastion};
    Cell at(Point q) const {
        if(const auto c=p_.at(q))return *c;
        auto old=Nether_Structures::block_at(old_,q[0],80+q[1],q[2]);
        if(old)return {q,*old,0};
        if(q[2]*p_.anchor.face>=24&&q[2]*p_.anchor.face<=29&&q[1]<p_.anchor.wall[1])
            return {q,B::Nether_Rock,0};
        return {q,B::Air,0};
    }
    bool collides(glm::vec3 feet) const {
        constexpr float half=Config::player_width/2.f-.0002f,eps=.0001f;
        const glm::vec3 lo=feet-glm::vec3(half,-eps,half);
        const glm::vec3 hi=feet+glm::vec3(half,Config::player_height-eps,half);
        const auto l=glm::ivec3(glm::floor(lo)),r=glm::ivec3(glm::floor(hi));
        for(int y=l.y;y<=r.y;++y)for(int z=l.z;z<=r.z;++z)for(int x=l.x;x<=r.x;++x){
            const auto c=at({x,y,z});if(c.type==B::Air)continue;
            Shape_Box boxes[16];int count=1;
            const glm::vec3 b{x,y,z};
            boxes[0]={glm::vec3(0),glm::vec3(1)};
            if(c.type==B::Nether_Brick_Stairs)count=shape_boxes(Block_Shape::Stairs,c.meta,boxes);
            else if(c.type==B::Nether_Brick_Fence)count=shape_boxes(Block_Shape::Fence,0,boxes);
            for(int i=0;i<count;++i)
                if(glm::all(glm::greaterThan(hi,b+boxes[i].lo+glm::vec3(eps)))&&
                   glm::all(glm::lessThan(lo,b+boxes[i].hi-glm::vec3(eps))))return true;
        }
        return false;
    }
public:
    glm::vec3 feet;
    explicit Floor_Scene(const Plan& p):p_(p),feet(p.anchor.wall[0]+.5f,p.anchor.wall[1],p.anchor.wall[2]+.5f){}
    void travel(float x,float z){
        constexpr float step=Config::player_step_height;
        assert(!collides(feet)&&collides(feet-glm::vec3(0,.05f,0)));
        for(int i=0;i<2048;++i){
            const float dx=x-feet.x,dz=z-feet.z,max=std::max(std::abs(dx),std::abs(dz));
            if(max<.001f)return;
            assert(dx==0.f||dz==0.f);
            const float n=std::min(max,.0625f)/max;
            auto target=feet+glm::vec3(dx*n,0,dz*n);
            if(collides(target))target.y+=step;
            if(collides(target)){
                std::cerr<<"blocked travel from "<<feet.x<<','<<feet.y<<','<<feet.z<<" to "<<x<<','<<z<<'\n';
                assert(false);
            }
            if(!collides(target-glm::vec3(0,.05f,0))){
                target.y-=step;assert(!collides(target));
            }
            assert(collides(target-glm::vec3(0,.05f,0)));
            feet=target;
        }
        assert(false);
    }
};

int main(){
    const auto dry=[](Point p){return p[1]<=0?B::Nether_Rock:B::Air;};
    auto flat=find_anchor(dry);assert(flat&&flat->face==-1&&flat->natural_path.size()==6);
    assert(!find_anchor([](Point){return B::Lava;}));
    assert(!find_anchor([](Point){return B::Nether_Rock;}));
    assert(!find_anchor([&](Point p){return std::abs(p[2])==27&&p[1]>=1?B::Basalt:dry(p);}));
    assert(!find_anchor([&](Point p){return p[1]==0&&std::abs(p[2])>=26?B::Water:dry(p);}));
    auto only_south=find_anchor([&](Point p){return p[2]<0?B::Lava:dry(p);});assert(only_south&&only_south->face==1);
    auto natural=find_anchor([](Point p){
        if(p[0]!=1||p[2]>0||p[2]<-29)return B::Nether_Rock;
        return p[1]<=(p[2]<=-27?2:p[2]<=-25?3:4)?B::Basalt:B::Air;
    });
    assert(natural&&natural->wall==(Point{1,5,-24})&&natural->outside==(Point{1,3,-29}));
    unsigned walked=0;
    for(int f:{-1,1})for(int y=-3;y<=5;++y)for(int x:{-6,0,6}){
        auto p=make_plan(Anchor{f,{x,y,24*f},{x,y,29*f},{}});
        assert(!p.cells.empty()&&p.cells==make_plan(p.anchor).cells);
        // Normal eye level sees through the entire vault even on its biggest descent.
        for(int i=0;i<=4;++i){
            const auto sight=p.at({x,std::max(y,1)+1,(23-i)*f});
            assert(sight&&sight->type==B::Air);
        }
        for(const Point q:{lower_chest,upper_chest,lower_watch,upper_watch,
                           translated_y(lower_watch,-1),translated_y(upper_watch,-1),
                           translated_y(lower_watch,1),translated_y(upper_watch,1)})assert(!p.at(q));
        std::set<Point> unique;
        for(const auto& c:p.cells){
            assert(unique.insert(c.p).second&&std::abs(c.p[0])<=max_x&&std::abs(c.p[2])<=max_z&&
                   c.p[1]>=min_y&&c.p[1]<=max_y&&c.type!=B::Lava&&c.type!=B::Water&&c.type!=B::Chest);
            if(c.type==B::Nether_Brick_Stairs)
                assert(c.meta==Block_Meta::facing_north||c.meta==Block_Meta::facing_south);
            else assert(c.meta==0);
        }
        // Traverse, not just inspect coordinates: real stock staircase AABBs
        // with the player's 0.6×1.8 shape and half-block automatic step limit.
        Floor_Scene scene(p);
        const float near=float(14*f)+.5f, wall=float(24*f)+.5f, xx=float(x)+.5f;
        scene.travel(xx,near);assert(scene.feet.y==1.f);
        scene.travel(11.5f,near);scene.travel(11.5f,17.5f);scene.travel(17.5f,17.5f);
        scene.travel(17.5f,8.5f);assert(scene.feet.y==6.f);
        scene.travel(13.5f,8.5f);scene.travel(17.5f,8.5f);
        scene.travel(17.5f,-16.5f);assert(scene.feet.y==1.f);
        scene.travel(11.5f,-16.5f);scene.travel(11.5f,near);
        scene.travel(xx,near);scene.travel(xx,wall);assert(scene.feet.y==float(y));
        ++walked;
    }
    auto malformed=make_plan(Anchor{2,{0,0,0},{},{}});
    assert(malformed.cells.empty());
    std::cout<<"PASS "<<walked<<" physical gate/ramp/treasury/back routes (actual stair box, no jump), dry slope and wet/cliff/solid negatives, legacy chest/watch non-ownership, deterministic bounded overlay\n";
}
