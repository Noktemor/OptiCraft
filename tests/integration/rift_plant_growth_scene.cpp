#include "world/crafting/Chorus_Cultivation.h"
#include "world/crafting/Crop_Manager.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "entities/player/Inventory.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <thread>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
namespace fs=std::filesystem;namespace C=Chorus_Cultivation;using B=Block_Types;using P=glm::ivec3;
static constexpr P root_cell{16,705,16},up{0,1,0},wild{26,705,16};
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static C::Cell as_cell(B b,uint8_t m){
    if(b==B::Air)return {C::Kind::Air,0};if(b==B::End_Stone)return {C::Kind::Soil,0};
    if(b==B::Chorus_Plant&&(m==C::root||C::is_child(m)))return {C::Kind::Cultivated,m};
    return {C::Kind::Blocked,0};
}
template<class Read> static std::vector<P> occupied(Read read,bool check=true){
    std::vector<P> v;bool lateral=false;
    for(int y=0;y<=C::height_limit;++y)for(int x=-C::horizontal_limit;x<=C::horizontal_limit;++x)
        for(int z=-C::horizontal_limit;z<=C::horizontal_limit;++z){
            const auto p=root_cell+P(x,y,z);const auto c=read(p);
            if(c.kind!=C::Kind::Cultivated)continue;
            v.push_back(p);lateral|=x||z;
            if(check)ck(C::support(p,read)==C::Support::Valid,"every cultivated cell has valid directed ancestry");
        }
    if(check)ck(v.size()>4&&v.size()<=C::node_limit&&lateral,"bounded branching instead of two cells");
    return v;
}
static void native(Chunk_Manager& w){
    Crop_Manager crop;std::vector<P> changes;
    auto read=[&](P p){const auto c=w.get_chunk_coords_for_world(p.x,p.y,p.z);if(!w.is_chunk_loaded(c.x,c.y,c.z))return C::Cell{};return as_cell(w.get_block_world(p.x,p.y,p.z),w.get_block_meta_world(p.x,p.y,p.z));};
    auto set=[&](P p,B b){ck(w.set_block_world(p.x,p.y,p.z,b),"world fixture edit");};
    Inventory bag;bag.set_mode(Game_Mode::Survival);(void)bag.try_add(B::Chorus_Fruit,1);
    ck(bag.use_selected_after_commit(B::Chorus_Fruit,[&]{return crop.plant_chorus_world(root_cell,w);})&&bag.get_selected_stack().is_empty(),"one fruit consumed on real planting");
    set(root_cell+up,B::Stone);crop.update(60,w,changes);ck(changes.empty(),"blocked first crown");
    set(root_cell+up,B::Air);crop.update(49,w,changes);ck(read(root_cell+up).kind==C::Kind::Air,"not early");
    crop.update(1,w,changes);ck(read(root_cell+up).metadata==C::crown,"first tip after 50s");
    for(int i=0;i<25;++i)crop.update(50,w,changes);
    auto all=occupied(read);ck(read(wild).kind==C::Kind::Blocked,"wild plant not adopted");
    ck(all.size()==C::node_limit,"full growth cap");
    auto saved=crop.serialize();unsigned indexed=0;std::istringstream rows(saved);std::string line;
    while(std::getline(rows,line))if(line.starts_with("H "))++indexed;
    ck(indexed==all.size()-1,"every daughter in durable sparse index");
    Crop_Manager restored;restored.deserialize(saved);ck(restored.serialize().find("H ")!=std::string::npos,"saved descendants restored");
    auto tip=std::ranges::find_if(all,[&](P p){return C::is_crown(read(p).metadata);});ck(tip!=all.end(),"harvestable tip");
    ck(restored.harvest_chorus_world(*tip,w)&&!restored.harvest_chorus_world(*tip,w),"tip harvest only once");
    for(int i=0;i<4;++i)restored.update(50,w,changes);
    all=occupied(read);ck(all.size()==C::node_limit,"regrowth from surviving stem");
    auto later=std::ranges::find_if(all,[&](P p){return C::is_stem(read(p).metadata)&&p.y>root_cell.y+1;});
    ck(later!=all.end(),"branch stem");
    const auto cut=*later;set(cut,B::Air);restored.notify_chorus_removed(cut);
    for(int i=0;i<3;++i)restored.update(1,w,changes,false,{},0.f);
    // All remaining cultivated cells still trace to the root, without resetting growth.
    const auto remainder=occupied(read,false);
    for(const auto p:remainder)ck(C::support(p,read)==C::Support::Valid,"orphan subtree cleaned even with random ticks off");
    ck(remainder.size()<all.size()&&remainder.size()>1,"cut only dependent branch, not whole plant");
    // Unknown lineage must block harvest and prevent removal until the section exists.
    const auto exemplar=std::ranges::find_if(remainder,[&](P p){return C::is_child(read(p).metadata);});
    ck(exemplar!=remainder.end(),"remaining branch");
    const auto missing=C::parent(*exemplar,read(*exemplar).metadata);
    ck(C::support(*exemplar,[&](P p){return p==missing?C::Cell{}:read(p);})==C::Support::Unknown,"unresident parent is unknown");
    set(root_cell,B::Air);restored.notify_chorus_removed(root_cell);
    for(int i=0;i<4;++i)restored.update(1,w,changes,false,{},0.f);
    ck(occupied(read,false).empty()&&restored.size()==0&&w.get_block_world(wild.x,wild.y,wild.z)==B::Chorus_Plant,"root loss removes only owned plant");
    std::cout<<"PASS 24 cells, branches, exact seed payment, obstruction, one harvest, regrowth, persisted ownership, cut subtree/root and unknown lineage\n";
}
int main(int argc,char**argv)try{
    ck(argc==4&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    std::string action=argv[1],mode=argv[3];const fs::path path=argv[2];World_File f(path/"world.json");
    if(action=="verify"){
        World_Settings s;ck(f.load(s),"saved world");
        World_Generator gen("Classic",s.seed,Dimension_Id::Superflat);gen.set_generation_algorithm(9);gen.set_hydrology_revision(2);Chunk_Block_Grid grid;
        ck(f.load_chunk(0,22,0,gen.get_storage_key(),grid),"saved plant section");
        auto read=[&](P p){return as_cell(grid.get(p.x,p.y-704,p.z),grid.get_meta(p.x,p.y-704,p.z));};
        ck(grid.get(wild.x,1,wild.z)==B::Chorus_Plant&&grid.get_meta(wild.x,1,wild.z)==0,"wild preserved");
        if(mode=="cut")ck(occupied(read,false).empty(),"all disconnected cells cleaned");else{
            const auto all=occupied(read);
            std::ifstream in(path/"crops_superflat.txt");std::string line;unsigned indexed=0;while(std::getline(in,line))if(line.starts_with("H "))++indexed;
            ck(indexed==all.size()-1,"persistent indexed descendants");
        }
        std::cout<<"PASS live saved "<<mode<<" with wild plant unchanged\n";return 0;
    }
    ck(fs::create_directories(path),"fresh path");World_Settings s;s.name="Rift cultivation";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    s.game_mode="survival";s.difficulty=0;s.day_time=.25f;s.has_player_position=true;s.player_x=10.5f;s.player_y=705;s.player_z=16.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);
    if(action=="seed")s.game_rules.random_tick_speed=4096;
    ck(f.save(s),"settings");auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);
    Chunk_Block_Grid floor;for(int x=0;x<32;++x)for(int z=0;z<32;++z)floor.set(x,0,z,B::Stone);
    floor.set(root_cell.x,0,root_cell.z,B::End_Stone);floor.set(wild.x,1,wild.z,B::Chorus_Plant);
    if(action=="seed"){floor.set(root_cell.x,1,root_cell.z,B::Chorus_Plant);floor.set_meta(root_cell.x,1,root_cell.z,C::root);}
    ck(f.save_chunk(0,22,0,gen->get_storage_key(),floor)&&f.flush_chunks(gen->get_storage_key()),"floor");
    if(action=="seed"){std::ofstream out(path/"crops_superflat.txt");out<<"16 705 16 8 0 50\n";ck(bool(out),"root owner");return 0;}
    ck(action=="native","action");
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,gen->get_storage_key());w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,22,0);++i){w.update_player_position(10.5f,705,16.5f);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,22,0),"resident fixture");native(w);
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
