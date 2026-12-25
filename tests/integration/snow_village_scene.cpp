#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "mobs/village/Village_System.h"
#include "world/blocks/Snow_Layers.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <thread>
#include <chrono>
#include <stdexcept>
#include <cmath>
using B=Block_Types;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static float top(float x,float half){const float edge=x+half-.001f;return edge>=24?705.876f:edge>=16?705.501f:705.f;}
static void feet(float y,float expected,const char* name){std::cout<<name<<" feet "<<y<<" expected "<<expected<<'\n';ck(std::abs(y-expected)<.025f,name);}
static std::optional<V> find(std::string data,unsigned id){
    std::istringstream in(data);std::string line;while(std::getline(in,line)){
        std::istringstream row(line);std::string tag;unsigned i;V p;
        if(row>>tag>>i>>p.x>>p.y>>p.z&&(tag=="R"||tag=="G")&&i==id)return p;
    }return {};
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[2]);World_File file(root/"world.json");const std::string mode=argv[1];
    if(mode=="verify"){
        std::ifstream in(root/"villagers.txt");std::stringstream ss;ss<<in.rdbuf();ck(bool(in),"village file");
        for(unsigned id:{41,42,43}){
            auto p=find(ss.str(),id);ck(p&&p->x>.6f&&p->x<31.4f,"saved owner resident on fixture");
            feet(p->y,top(p->x,id==43?.6f:.29f),id==43?"iron golem":id==42?"half resident":"dust resident");
        }
        std::cout<<"PASS actual three village owners retained exact support.\n";return 0;
    }
    ck(std::filesystem::create_directories(root),"fresh");
    World_Settings s;s.name="Village snow walking";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=20.5f;s.player_y=709;s.player_z=10.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(s),"world");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z){grid.set(x,0,z,B::Stone);if(x>=8){grid.set(x,1,z,Snow_Layers::block);grid.set_meta(x,1,z,x<16?0:x<24?3:6);}}
    ck(file.save_chunk(0,22,0,key,grid)&&file.flush_chunks(key),"floor");
    {std::ofstream out(root/"villagers.txt");out<<"VILLAGE_1 100\nR 41 12.5 705 13.5 0 0 0 0 0 0 0 0 0 600 20 0 \"\"\nR 42 20.5 705 13.5 0 0 0 0 0 0 0 0 0 600 20 0 \"\"\nG 43 27.5 705 18.5 27.5 705 18.5 100 \"\" 1\n";ck(bool(out),"owners");}
    if(mode=="native"){
        Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(file,key);w.set_vertical_radius(1);
        for(int i=0;i<2000&&!w.is_chunk_loaded(0,22,0);++i){w.update_player_position(16,705,16);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
        ck(w.is_chunk_loaded(0,22,0),"resident");
        Mob_Nav::System nav;
        ck(nav.passable(w,{20.5f,705.f,15.5f},.58f,1.88f,Mob_Nav::Travel::Ground),"logical planning cell");
        ck(!nav.passable(w,{20.5f,705.f,15.5f},.58f,1.88f,Mob_Nav::Travel::Ground,true),"exact rejects sunk actor");
        ck(nav.passable(w,{20.5f,705.501f,15.5f},.58f,1.88f,Mob_Nav::Travel::Ground,true),"exact accepts half snow");
        ck(!nav.passable(w,{23.95f,705.501f,15.5f},1.2f,2.75f,Mob_Nav::Travel::Ground,true),"exact mixed footprint rejects clipping");
        ck(nav.passable(w,{23.95f,705.876f,15.5f},1.2f,2.75f,Mob_Nav::Travel::Ground,true),"exact mixed footprint highest support");
        Village_System v;std::ifstream in(root/"villagers.txt");std::stringstream tmp;tmp<<in.rdbuf();v.deserialize(tmp.str());
        const V focus{20.5f,705,18.5f};std::vector<V> enemies{{20.5f,705,18.5f}};
        auto tick=[&]{nav.tick(w,focus);v.tick(.05f,focus,false,w,nav,enemies,[](auto,float,float){return false;});std::this_thread::sleep_for(std::chrono::milliseconds(1));};
        tick();
        for(unsigned id:{41,42,43}){auto p=find(v.serialize(),id);ck(p.has_value(),"live owner");feet(p->y,top(p->x,id==43?.6f:.29f),"initial snapped owner");}
        bool downhalf=false,downbare=false;float minx=27.5f;
        for(int i=0;i<280;++i){
            tick();auto p=find(v.serialize(),43);ck(p.has_value(),"golem alive");minx=std::min(minx,p->x);
            if(p->x>17&&p->x<23&&std::abs(p->y-705.501f)<.025f){downhalf=true;enemies[0]={10.5f,705,18.5f};}
            if(p->x>9&&p->x<15&&std::abs(p->y-705.f)<.025f)downbare=true;
            if(downhalf&&downbare)break;
        }
        std::cout<<"golem minimum x "<<minx<<" half="<<downhalf<<" bare="<<downbare<<'\n';ck(downhalf&&downbare,"golem route descending layered snow");
        enemies[0]={20.5f,705,18.5f};bool uphalf=false,upthick=false;
        for(int i=0;i<280;++i){
            tick();auto p=find(v.serialize(),43);ck(p.has_value(),"golem alive");
            if(p->x>17&&p->x<23&&std::abs(p->y-705.501f)<.025f){uphalf=true;enemies[0]={29.5f,705,18.5f};}
            if(p->x>25&&p->x<31&&std::abs(p->y-705.876f)<.025f)upthick=true;
            if(uphalf&&upthick)break;
        }
        std::cout<<"golem ascent half="<<uphalf<<" thick="<<upthick<<'\n';ck(uphalf&&upthick,"golem route ascending");
        std::cout<<"PASS village actual navigation and exact snow support.\n";
    }
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
