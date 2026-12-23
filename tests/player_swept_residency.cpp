#include "entities/player/Player_Swept_Residency.h"
#include <cassert>
#include <set>
#include <tuple>
#include <vector>
#include <random>
#include <iostream>
struct World {
    std::set<std::tuple<int,int,int>> unavailable;
    mutable std::set<std::tuple<int,int,int>> visited;
    static int div(int p) {return p>=0?p/32:(p+1)/32-1;}
    glm::ivec3 get_chunk_coords_for_world(int x,int y,int z) const {return {div(x),div(y),div(z)};}
    bool is_chunk_loaded(int x,int y,int z) const {visited.emplace(x,y,z);return !unavailable.contains({x,y,z});}
};
int main(){
    using Player_Swept_Residency::ready;
    World w;
    glm::vec3 size{.6f,1.8f,.6f};
    std::vector<glm::ivec3> blocked;
    const auto check=[&](glm::vec3 a,glm::vec3 b,float support=0.f){
        blocked.clear();w.visited.clear();
        return ready(w,a,b,size,support,[&](glm::ivec3 c){blocked.push_back(c);});
    };
    for(int d:{-1,1}){
        glm::vec3 a{8.f*d,65,8},b{158.f*d,65,8}; // 300/s * 0.5 s
        assert(check(a,b));
        w.unavailable.insert({d*2,2,0});
        assert(!check(a,b) && blocked.size()==1);
        assert(blocked.front()==glm::ivec3(d*2,2,0));
        w.unavailable.clear();
    }
    w.unavailable.insert({-1,2,0});
    assert(!check({.1f,65,8},{.1f,65,8}));
    w.unavailable.clear();
    w.unavailable.insert({0,1,0});
    assert(check({8,64,8},{9,64,8}));
    assert(!check({8,64,8},{9,64,8},.05f));
    assert(!check({8,90,8},{8,39,8}));
    assert(check({8,64.2f,8},{9,64.2f,8},.05f));
    assert(!check({8,64.2f,8},{9,64.2f,8},.6f));
    w.unavailable.clear();
    w.unavailable.insert({1,2,1});
    assert(!check({8,65,8},{62,65,62}));
    w.unavailable.clear();
    assert(check({8,-258,8},{8,-300,8}));
    assert(!check({NAN,64,8},{9,64,8}));
    assert(!check({8,64,8},{9,64,8},-1.f));
    assert(!check({8,64,8},{1e30f,64,8}));
    assert(!check({8,64,8},{1000000,64,8}));
    // Independent dense-sampling oracle for axis sweeps. Motion is continuous
    // and the body overlaps previous samples (step <= 0.1 block).
    std::mt19937 rnd(227);
    for(unsigned i=0;i<1600;++i){
        glm::vec3 a{float(int(rnd()%160)-80)+.25f,float(int(rnd()%160)-80)+.25f,float(int(rnd()%160)-80)+.25f};
        glm::vec3 b=a;
        const unsigned axis=i%3;
        const float delta=(i%2?-1.f:1.f)*(i%4<2?300.f:1000.f)*(.01f+float(rnd()%20)*.01f);
        b[axis]+=delta;
        const float support=i%3==0?.6f:(i%3==1?.05f:0.f);
        assert(check(a,b,support));
        const auto n=static_cast<int>(std::ceil(std::abs(delta)/.1f));
        std::set<std::tuple<int,int,int>> expected;
        for(int j=0;j<=n;++j){
            const glm::vec3 c=a+(b-a)*(float(j)/float(n));
            constexpr float eps=.001f;
            const auto lo=glm::vec3(c.x-size.x*.5f+eps,c.y+(support>0?-support:eps),c.z-size.x*.5f+eps);
            const auto hi=c+glm::vec3(size.x*.5f-eps,size.y-eps,size.x*.5f-eps);
            const auto l=w.get_chunk_coords_for_world(int(std::floor(lo.x)),int(std::floor(lo.y)),int(std::floor(lo.z)));
            const auto h=w.get_chunk_coords_for_world(int(std::floor(hi.x)),int(std::floor(hi.y)),int(std::floor(hi.z)));
            for(int x=l.x;x<=h.x;++x)for(int y=l.y;y<=h.y;++y)for(int z=l.z;z<=h.z;++z)
                if(y>=Config::world_min_chunk_y&&y<=Config::world_max_chunk_y)expected.emplace(x,y,z);
        }
        // Dense samples sometimes lose a boundary to interpolation roundoff;
        // at minimum every independently sampled section must be contained.
        for(auto key:expected)assert(w.visited.contains(key));
        if(!expected.empty()){
            auto key=*std::next(expected.begin(),rnd()%expected.size());
            w.unavailable.insert(key);
            assert(!check(a,b,support)&&blocked.size()==1);
            const auto p=blocked.front();
            assert((std::tuple{p.x,p.y,p.z}==key));
            w.unavailable.clear();
        }
    }
    std::cout<<"1600 independent sampled sweeps at 300/1000 blocks/s; ";
    std::cout<<"Swept residency: intermediate section, negatives, body width, support, vertical, diagonal and invalid inputs PASS\n";
}
