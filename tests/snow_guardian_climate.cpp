#include "mobs/village/Snow_Guardian_Climate.h"
#include <cassert>
#include <iostream>
#include <limits>
using namespace Snow_Guardian_Climate;
int main(){
    for(auto b:{Biome_Id::Desert,Biome_Id::Stone_Desert,Biome_Id::Badlands,Biome_Id::Savanna,Biome_Id::Jungle,Biome_Id::Mangrove_Swamp})assert(hot_biome(b));
    for(auto b:{Biome_Id::Plains,Biome_Id::Forest,Biome_Id::Snowy_Taiga,Biome_Id::Cold_Desert,Biome_Id::High_Mountains,Biome_Id::Count})assert(!hot_biome(b));
    assert(allowed_dimension(Dimension_Id::Overworld)&&allowed_dimension(Dimension_Id::Single_Biome)&&!allowed_dimension(Dimension_Id::Nether));
    int reads=0,hot_reads=0,wet_reads=0;
    bool ready=true,hot=false,wet=false;
    auto resident=[&](glm::ivec3){++reads;return ready;};
    auto climate=[&]{++hot_reads;return hot;};
    auto moisture=[&]{++wet_reads;return wet;};
    auto run=[&](bool resistant=false){return pulse({8.5f,32,8.5f},1.9f,resistant,resident,climate,moisture);};
    assert(run()==0&&reads==3&&hot_reads==1&&wet_reads==1);
    ready=false;assert(run()==0&&hot_reads==1&&wet_reads==1);
    ready=true;hot=true;assert(run()==1&&wet_reads==1);
    wet=true;assert(run()==1&&wet_reads==1); // one cause is sufficient
    assert(run(true)==1&&wet_reads==2); // water is not fire
    wet=false;assert(run(true)==0&&wet_reads==3);
    hot=false;wet=true;assert(run()==1);
    assert(pulse({std::numeric_limits<float>::quiet_NaN(),0,0},1.9f,false,resident,climate,moisture)==0);
    assert(pulse({0,float(Config::world_max_y),0},1.9f,false,resident,climate,moisture)==0);
    std::cout<<"PASS explicit hot palettes, dry/wet/heat/resistance, single pulse, exact body and bounds\n";
}
