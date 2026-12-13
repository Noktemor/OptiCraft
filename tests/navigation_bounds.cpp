#include "mobs/navigation/Navigation_Bounds.h"
#include <random>
#include <iostream>
using namespace Mob_Nav;
int main(){std::mt19937 rng(20261211);std::uniform_real_distribution<float> x(-7999999,7999999), y(Config::world_min_y,Config::world_max_y), h(.1f,16.f);size_t accepted=0;bool ok=true;size_t max_cells=0;
for(int i=0;i<100000;++i){glm::vec3 a{x(rng),y(rng),x(rng)},b{x(rng),y(rng),x(rng)};Search_Settings s{h(rng)*.5f,h(rng),i%2?Travel::Ground:Travel::Flying,8500};auto bounds=navigation_bounds(a,b,s);if(!bounds){ok=false;continue;}++accepted;auto& g=bounds->grid;size_t cells=size_t(g.sx)*g.sy*g.sz;max_cells=std::max(cells,max_cells);ok &= g.sx>0&&g.sy>0&&g.sz>0&&cells<=navigation_max_snapshot_cells&&g.oy>=Config::world_min_y&&g.oy+g.sy-1<=Config::world_max_y;ok &= std::abs(bounds->goal.x-bounds->from.x)<=19&&std::abs(bounds->goal.z-bounds->from.z)<=19&&std::abs(bounds->goal.y-bounds->from.y)<=(s.travel==Travel::Flying?19:5);}
std::cout<<"bounded_random_corridors="<<accepted<<"/100000 max_cells="<<max_cells<<" valid="<<ok<<'\n';return !ok;}
