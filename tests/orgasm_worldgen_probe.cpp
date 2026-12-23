#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/lighting/Light_System.h"
#include <chrono>
#include <iostream>
#include <algorithm>
#include <array>
#include <vector>
#include <memory>
using Clock=std::chrono::steady_clock;
int main(){
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);
    gen->set_generation_algorithm(9);
    std::vector<double> cold,warm;
    std::array<uint16_t,Chunk_Block_Grid::voxel_count> a{},b{};
    for(int i=0;i<30;++i){
        const int x=(i-15)*13,z=(i%7-3)*17,y=(i%3==0?0:2);
        Chunk_Block_Grid first,second;
        auto start=Clock::now();gen->generate_chunk(first,x,y,z);
        cold.push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
        start=Clock::now();gen->generate_chunk(second,x,y,z);
        warm.push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
        first.unpack(a.data());second.unpack(b.data());
        if(a!=b||first.packed_meta_entries()!=second.packed_meta_entries())return 2;
    }
    auto show=[](const char* label,auto data){
        std::sort(data.begin(),data.end());
        std::cout<<label<<" p50_ms="<<data[data.size()/2]<<" p95_ms="<<data[data.size()*95/100]
          <<" max_ms="<<data.back()<<" samples="<<data.size()<<std::endl;
    };
    show("V9_FIRST_TOUCH",cold);show("V9_REPEAT",warm);
    std::cout<<"V9 single-thread complete material grid, deterministic block/meta 30/30 PASS\n";
    // A second independent generator and coordinate range isolates cold
    // actual worker preparation + finalization + its initial light field.
    auto fullGen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);
    fullGen->set_generation_algorithm(9);
    std::vector<double> fullCold,fullWarm;
    auto make=[&](int x,int y,int z,std::vector<double>& timing){
        const auto start=Clock::now();
        auto c=std::make_unique<Chunk>(x,y,z,*fullGen);
        auto prepared=fullGen->prepare_chunk_column(x,z,{y});
        fullGen->generate_prepared_chunk(prepared,0,*c);
        c->finish_generation(false,true);
        Light_System::initialize_worker_light(*c,*fullGen,false,fullGen->prepared_terrain_heights(prepared),true);
        timing.push_back(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
        return c;
    };
    std::array<uint8_t,Chunk_Light_Grid::byte_count> la{},lb{};
    for(int i=0;i<30;++i){
        const int x=500+(i-15)*13,z=-500+(i%7-3)*17,y=(i%3==0?0:2);
        auto first=make(x,y,z,fullCold),second=make(x,y,z,fullWarm);
        first->get_blocks().unpack(a.data());second->get_blocks().unpack(b.data());
        first->get_light_grid().unpack(la.data());second->get_light_grid().unpack(lb.data());
        if(a!=b||la!=lb||first->get_blocks().packed_meta_entries()!=second->get_blocks().packed_meta_entries())return 3;
    }
    show("V9_WORKER_FIRST_TOUCH",fullCold);show("V9_WORKER_REPEAT",fullWarm);
    std::cout<<"V9 single-thread worker complete private chunk with initial light 30/30 PASS\n";
}
