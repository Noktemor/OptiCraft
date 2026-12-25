#include "physics/Falling_Blocks.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <vector>
#include <algorithm>
#include <array>
using B=Block_Types;
using Cell=Falling_Blocks::Cell;
struct Field {
    int w,h=48,d;
    std::vector<Cell> cells;
    Field(int x,int z):w(x),d(z),cells(size_t(w)*d*h){}
    bool valid(glm::ivec3 p) const{return p.x>=0&&p.x<w&&p.y>=0&&p.y<h&&p.z>=0&&p.z<d;}
    Cell& at(glm::ivec3 p){assert(valid(p));return cells[(size_t(p.y)*d+p.z)*w+p.x];}
    std::optional<Cell> read(glm::ivec3 p){return valid(p)?std::optional<Cell>{at(p)}:std::nullopt;}
    bool move(glm::ivec3 from,glm::ivec3 to,Cell top,Cell bottom){at(to)=top;at(from)=bottom;return true;}
};
static constexpr B mats[]={B::Sand,B::Red_Sand,B::Gravel,B::Echo_Sand};
int main(int argc,char**){
    const bool baseline=argc>1;
    using Clock=std::chrono::steady_clock;
    for(int n:{1,24,256,1024,4096,8192}){
        Field f(std::min(n,128),(n+127)/128);Falling_Blocks sim;
        for(int i=0;i<n;++i){
            const int x=i%128,z=i/128;f.at({x,10,z})={B::Stone,0};
            f.at({x,24,z})={mats[i%4],uint8_t(i%7)};
            assert(sim.try_notify({x,24,z}));
        }
        size_t total=0;double sum=0,maxms=0;
        for(int t=1;t<=13;++t){
            const auto start=Clock::now();
            const auto moved=sim.tick({10000,24,10000},[&](auto p){return f.read(p);},[&](auto... a){return f.move(a...);});
            const double ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
            sum+=ms;maxms=std::max(maxms,ms);total+=moved;
            if(!baseline){
                assert(moved==size_t(n));
                for(int i=0;i<n;++i){auto c=f.at({i%128,24-t,i/128});assert(c.type==mats[i%4]&&c.meta==i%7);}
            }
        }
        std::cout<<"N="<<n<<" moves13="<<total<<" expected="<<13*n<<" mean_ms="<<sum/13<<" max_ms="<<maxms<<'\n';
        if(!baseline){
            size_t lands=0;
            sim.tick({10000,24,10000},[&](auto p){return f.read(p);},[&](auto... a){return f.move(a...);},[](auto...){return false;},[](auto...){return false;},[&](auto p,Cell c){assert(p.y==11&&c.type==B::Stone);++lands;});
            assert(lands==size_t(n));
            for(int x=0;x<f.w;++x)for(int z=0;z<f.d;++z)for(int y=12;y<f.h;++y)assert(f.at({x,y,z}).type==B::Air);
        }
    }
    if(baseline)return 0;
    // Fresh streamed curtain: only local discovery, no pre-existing notifications.
    Field f(15,15);Falling_Blocks sim;
    for(int x=0;x<15;++x)for(int z=0;z<15;++z){
        f.at({x,5,z})={B::Stone,0};
        for(int y=16;y<24;++y)f.at({x,y,z})={mats[(y+x+z)%4],uint8_t(y)};
    }
    for(int tick=1;tick<=10;++tick){
        const auto n=sim.tick({7,20,7},[&](auto p){return f.read(p);},[&](auto... a){return f.move(a...);});
        assert(n==1800);
        for(int x=0;x<15;++x)for(int z=0;z<15;++z)for(int y=16;y<24;++y){
            const auto c=f.at({x,y-tick,z});assert(c.type==mats[(y+x+z)%4]&&c.meta==y);
        }
    }
    // A remote tower with only the bottom cell awakened still moves cohesively.
    Field tower(1,1);Falling_Blocks stack;for(int y=20;y<40;++y)tower.at({0,y,0})={mats[y%4],uint8_t(y)};
    stack.notify({0,19,0});
    for(int t=1;t<=8;++t){
        assert(stack.tick({10000,20,10000},[&](auto p){return tower.read(p);},[&](auto... a){return tower.move(a...);})==20);
        for(int y=20;y<40;++y)assert(tower.at({0,y-t,0}).meta==y);
    }
    // Failure and missing support cannot consume a falling cell or generate terrain.
    Field retry(1,1);Falling_Blocks active;retry.at({0,20,0})={B::Echo_Sand,5};
    active.notify({0,20,0});bool reject=true,missing=false;
    auto read=[&](glm::ivec3 p)->std::optional<Cell>{if(missing&&p.y==18)return {};return retry.read(p);};
    auto move=[&](auto... a){if(reject){reject=false;return false;}return retry.move(a...);};
    assert(active.tick({10000,20,10000},read,move)==0);
    assert(active.tick({10000,20,10000},read,move)==1);
    missing=true;for(int t=0;t<5;++t)assert(active.tick({10000,20,10000},read,move)==0);
    missing=false;assert(active.tick({10000,20,10000},read,move)==1&&retry.at({0,18,0}).meta==5);
    // Distance follows an individual moving anvil, not queue size or the
    // adjacent ordinary sand. A stacked pair stops together at solid support.
    {
        Field f(3,1);Falling_Blocks sim;
        for(int x=0;x<3;++x)f.at({x,10,0})={B::Stone,0};
        f.at({0,20,0})={B::Anvil,3};f.at({0,21,0})={B::Chipped_Anvil,2};
        f.at({1,18,0})={B::Damaged_Anvil,1};f.at({2,20,0})={B::Sand,0};
        sim.try_notify({0,20,0});sim.try_notify({0,21,0});sim.try_notify({1,18,0});sim.try_notify({2,20,0});
        std::array<unsigned,4> landed{};
        for(int t=0;t<20;++t)sim.tick({1,16,0},[&](auto p){return f.read(p);},
            [&](auto a,auto b,Cell c,Cell d){return f.move(a,b,c,d);},
            [](auto,auto){return false;},[](auto,auto){return false;},
            [&](glm::ivec3 p,Cell support,Cell material,unsigned distance){
                if(material.type==B::Anvil){assert(distance==9&&p.y==11&&support.type==B::Stone);++landed[0];}
                else if(material.type==B::Chipped_Anvil){assert(distance==9&&p.y==12&&support.type==B::Anvil);++landed[1];}
                else if(material.type==B::Damaged_Anvil){assert(distance==7&&p.y==11);++landed[2];}
                else if(material.type==B::Sand){assert(distance==0);++landed[3];}
            });
        assert((landed==std::array<unsigned,4>{1,1,1,1}));
        assert(f.at({0,11,0}).meta==3&&f.at({0,12,0}).meta==2&&f.at({1,11,0}).meta==1);
    }
    std::cout<<"PASS count-invariant speed, 8192 independent blocks, 1800 newly streamed stacked blocks, full columns, metadata, landing, missing support and retry.\n";
}
