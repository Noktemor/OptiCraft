#include "mobs/Whistler_Dance.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Pet_Save.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/blocks/Record_Player.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using K=Aquatic::Kind;using namespace std::chrono_literals;
static void ck(bool b,const char* why){if(!b)throw std::runtime_error(why);}
static constexpr glm::ivec3 player_cell{10,7,10};
static constexpr glm::vec3 bird_pos{12.5f,7.f,10.5f};
static void seed(std::ostream& out){
    out<<Pet_Save::magic<<'\n';
    for(auto name:{"Near bird","Far bird"}){
        Pet_Save::Record r;r.kind=K::CrestedWhistler;r.position=std::string_view(name)=="Near bird"?bird_pos:glm::vec3(20.5f,7.f,10.5f);
        r.health=5;r.state.tamed=true;r.state.sitting=true;r.custom_name=name;Pet_Save::write(out,r);
    }
}
static unsigned verify(std::istream& in){
    std::string line;std::getline(in,line);ck(line==Pet_Save::magic,"pet header");unsigned count=0;
    while(std::getline(in,line)){std::istringstream row(line);Pet_Save::Record r;ck(Pet_Save::read(row,r),"bird record");
        ck(r.health==5&&r.state.sitting&&r.state.tamed,"ordinary owner and sit are unchanged");
        if(r.custom_name=="Near bird"){ck(glm::distance(r.position,bird_pos)<.002f,"dance has no physical displacement");count|=1;}
        else if(r.custom_name=="Far bird"){ck(glm::distance(r.position,glm::vec3(20.5f,7.f,10.5f))<.002f,"distant bird unmoved");count|=2;}
        else ck(false,"unexpected pet");
    }return count;
}
int main(int argc,char** argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    std::string mode=argc==3?argv[1]:"native";const std::filesystem::path root=argv[argc-1];
    if(mode=="verify"){std::ifstream in(root/"pets_superflat.txt");ck(bool(in)&&verify(in)==3,"durable two birds");return 0;}
    ck(std::filesystem::create_directory(root),"fixture root");
    World_Settings s;s.name="Whistler dance";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.has_player_position=true;s.player_x=10.5f;s.player_y=7;s.player_z=14.5f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    c.set(player_cell.x,player_cell.y,player_cell.z,B::Record_Player);
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"resident floor");
    Block_Entity_Map entities;auto e=Block_Entity::make(Block_Entity_Type::Record_Player);Item_Stack disc{B::Dawn_Disc,1};ck(Record_Player::insert_from_inventory(disc,e),"record state");entities.emplace(player_cell,std::move(e));
    ck(Block_Entity_Store::save(root/"block_entities_superflat_Classic.json",entities),"record snapshot");
    {std::ofstream out(root/"pets_superflat.txt");seed(out);ck(bool(out),"pet save");}
    if(mode=="seed")return 0;
    unsigned queries=0;
    const auto found=Whistler_Dance::find({-.5f,7.f,-.5f},[&](auto p){++queries;return p==glm::ivec3(-1,7,-1)||p==glm::ivec3(-3,7,-1);});
    ck(found&&*found==glm::ivec3(-1,7,-1)&&queries<200,"bounded signed nearest query");
    ck(!Whistler_Dance::near({14.5f,7.f,10.5f},player_cell),"range excludes outside");
    for(float p=0;p<10;p+=.1f)ck(std::abs(Whistler_Dance::roll(p))<=13.f&&std::abs(Whistler_Dance::pitch(p))<=7.f&&Whistler_Dance::bounce(p)>=0.f&&Whistler_Dance::bounce(p)<=.0551f,"bounded visual pose");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto stop=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(10.5f,7,14.5f);std::this_thread::sleep_for(8ms);}ck(w.is_chunk_loaded(0,0,0),"resident");
    Mobs_Update m;std::ifstream in(root/"pets_superflat.txt");ck(m.load_pets(in),"owner loaded");Dropped_Item_Manager drops;Mob_Player_View p;p.position={10.5f,7,14.5f};p.overworld=false;
    auto record=w.get_block_entity(player_cell.x,player_cell.y,player_cell.z);ck(record&&Record_Player::playing(*record),"actual loaded record");
    setenv("OPTICRAFT_CMDFILE","fixture",1);
    for(int i=0;i<15;++i)m.update_tick(.05f,p,w,drops);
    record->record_ticks_left=0;
    for(int i=0;i<15;++i)m.update_tick(.05f,p,w,drops);
    std::ostringstream out;m.save_pets(out);std::istringstream saved(out.str());ck(verify(saved)==3,"both stable pets and position");
    std::cout<<"PASS owner active-to-expired transition, bounds and persistent identity\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
