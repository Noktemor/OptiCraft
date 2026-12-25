#include "physics/Falling_Blocks.h"
#include "physics/Falling_Support.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <map>
#include <array>
using B=Block_Types;using C=Falling_Blocks::Cell;using W=Falling_Blocks::Weak_Landing;using V=glm::ivec3;namespace fs=std::filesystem;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
struct Column {int x,z;B support;uint8_t meta;B falling;bool weak;};
static constexpr std::array<Column,7> cols{{
    {10,12,B::Torch,0,B::Sand,true},{14,12,B::Mine_Rail,0,B::Gravel,true},
    {18,12,B::Copper_Wire,0,B::Red_Sand,true},{22,12,static_cast<B>(412),0,B::Echo_Sand,true},
    {10,15,B::Stone_Slab,0,static_cast<B>(720),true},{14,15,B::Stone_Slab,Half_Block::upper_bit,B::Sand,false},
    {18,15,B::Stone,0,B::Gravel,false}
}};
static void native(){
    for(const auto& c:cols)ck(Falling_Support::weak(c.support,c.meta)==c.weak,"real catalog support classification");
    std::array<C,16> cells{};cells[7]={B::Torch,0};cells[8]={B::Sand,0};cells[9]={B::Gravel,0};
    Falling_Blocks sim;sim.try_notify({0,8,0});bool reject=true;unsigned drops=0;
    auto read=[&](V p)->std::optional<C>{if(p.x||p.z||p.y<0||p.y>=16)return {};return cells[p.y];};
    auto move=[&](V from,V to,C a,C b){cells[to.y]=a;cells[from.y]=b;return true;};
    auto shatter=[&](V p,C material,C support){
        if(!Falling_Support::weak(support.type,support.meta))return W::NotApplicable;
        if(reject){reject=false;return W::Retry;}
        ck(cells[p.y].type==material.type,"same cell retained");cells[p.y]={};++drops;return W::Dropped;
    };
    auto tick=[&]{return sim.tick({10000,8,10000},read,move,[](auto...){return false;},[](auto...){return false;},[](auto...){},shatter);};
    ck(tick()==0&&cells[8].type==B::Sand&&cells[9].type==B::Gravel&&drops==0,"failed publication holds both cells");
    ck(tick()==2&&cells[8].type==B::Gravel&&cells[9].type==B::Air&&drops==1,"drop wakes upper cell in same wave");
    ck(tick()==1&&cells[8].type==B::Air&&cells[7].type==B::Torch&&drops==2,"second item and support intact");
    ck(tick()==0&&drops==2,"no duplicate");
    cells[8]={B::Anvil,0};sim.notify({0,8,0});ck(tick()==0&&cells[8].type==B::Anvil&&drops==2,"anvil excluded");
    std::cout<<"PASS seven registry cases, failed admission, stacked same-tick wake, no duplicate, anvil owner untouched\n";
}
int main(int argc,char**argv)try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");if(argc==1){native();return 0;}
    ck(argc==4,"arguments");std::string mode=argv[1];bool enabled=std::string(argv[2])=="on";auto root=fs::path(argv[3]);World_File file(root/"world.json");
    World_Generator gen("Classic",31337,Dimension_Id::Superflat);gen.set_generation_algorithm(9);gen.set_hydrology_revision(2);const auto key=gen.get_storage_key();
    if(mode=="seed"){
        ck(fs::create_directories(root),"fresh");World_Settings s;s.name="Granular weak support";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=7.f;s.player_z=19.5f;s.day_time=.25f;
        s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Tile_Drops,enabled);ck(file.save(s),"settings");
        Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
        for(const auto& c:cols){grid.set(c.x,7,c.z,c.support);grid.set_meta(c.x,7,c.z,c.meta);grid.set(c.x,12,c.z,c.falling);}
        grid.set(10,13,12,B::Red_Sand);
        ck(file.save_chunk(0,0,0,key,grid)&&file.flush_chunks(key),"support and falling blocks");return 0;
    }
    ck(mode=="verify","mode");Chunk_Block_Grid grid;ck(file.load_chunk(0,0,0,key,grid),"saved section");
    for(const auto& c:cols){
        ck(grid.get(c.x,7,c.z)==c.support,"support block retained");
        if(c.support==B::Stone_Slab)ck(Half_Block::upper(grid.get_meta(c.x,7,c.z))==Half_Block::upper(c.meta),"slab orientation");
        ck(grid.get(c.x,8,c.z)==(c.weak?B::Air:c.falling),"shatter or settled exactly");
        for(int y=9;y<=13;++y)ck(grid.get(c.x,y,c.z)==B::Air,"fall finished");
    }
    std::ifstream in(root/"dropped_items_superflat.txt");Dropped_Item_Manager drops;if(in)ck(drops.load(in),"physical drop save");
    std::map<B,int> actual;for(auto& i:drops.get_items())if(!i.stack.is_empty())actual[i.stack.type]+=i.stack.count;
    std::map<B,int> expected;if(enabled){for(auto c:cols)if(c.weak)++expected[c.falling];++expected[B::Red_Sand];}
    for(auto [t,n]:actual)std::cout<<"drop "<<unsigned(t)<<" x"<<n<<'\n';
    ck(actual==expected,"exact physical items, tileDrops control");
    std::cout<<"PASS five fragile supports, extra stack, two solid controls, tileDrops "<<enabled<<"\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
