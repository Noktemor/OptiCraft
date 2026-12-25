#include "entities/items/Experience_Flask.h"
#include "entities/items/Dropped_Item.h"
#include "mobs/village/Village_System.h"
#include "mobs/navigation/Navigation_System.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "core/game/Hud_Item_Slot.h"
#include "utils/text/Localization.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <array>
using B=Block_Types;namespace fs=std::filesystem;using namespace std::chrono_literals;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
static int count(const Inventory& inv,B type){int n=0;for(size_t i=0;i<inv.get_panel_slot_count();++i){auto s=inv.get_panel_slot(i);if(s.type==type)n+=s.count;}return n;}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    const auto path=fs::absolute(argv[1]);ck(!fs::exists(path)&&fs::create_directories(path),"fresh");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    ck(get_block_props(Experience_Flask::item).is_item&&Localization::get().set_language("ru")&&
       make_hud_slot({Experience_Flask::item,1}).name=="Пузырёк опыта","real item");
    std::array<int,12> distribution{};
    for(int a=0;a<5;++a)for(int b=0;b<5;++b){int step=0;auto n=Experience_Flask::amount([&](int lo,int hi){
        ck(lo==0&&hi==4,"bounds");return step++?b:a;});ck(n==3+a+b,"exact XP total");++distribution[n];}
    for(int n=3;n<=11;++n)ck(distribution[n]==5-std::abs(n-7),"triangular distribution");
    const auto offers=Village::offers(Village::Profession::Cleric);
    ck(Village::job_for_block(unsigned(B::Alchemy_Station))==Village::Profession::Cleric&&offers[1].result==unsigned(Experience_Flask::item),"job and trade");
    World_Settings settings;settings.seed=31337;settings.generation_algorithm=9;settings.hydrology_revision=2;settings.dimension="superflat";
    World_File f(path/"world.json");ck(f.save(settings),"world");
    auto gen=std::make_shared<World_Generator>("Classic",settings.seed,Dimension_Id::Superflat);
    gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(gen);w.set_world_storage(f,gen->get_storage_key());w.set_vertical_radius(1);
    auto deadline=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<deadline){w.update_player_position(8.5f,7,8.5f);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    for(int x=5;x<15;++x)for(int z=5;z<15;++z){if(w.get_block_world(x,6,z)!=B::Stone)ck(w.set_block_world(x,6,z,B::Stone),"floor");}
    ck(w.set_block_world(10,7,8,B::Alchemy_Station),"workstation");
    Village_System v;v.deserialize("VILLAGE_1 50\nR 9 8.5 7 8.5 0 0 0 0 0 0 0 0 0 600 20 0\n");
    Mob_Nav::System nav;
    for(int i=0;i<25;++i)v.tick(.05f,{8.5f,7,10.5f},false,w,nav,{},[](const glm::vec3&,float,float){return false;});
    auto doc=v.serialize();std::stringstream rows(doc);std::string tag;uint64_t id;glm::vec3 p;int profession;
    rows>>tag>>id>>tag>>id>>p.x>>p.y>>p.z>>profession;if(profession!=8)std::cerr<<doc;ck(tag=="R"&&id==9&&profession==8,"real workstation claim");
    Village_System restored;restored.deserialize(doc);
    const auto eye=p+glm::vec3(0,1.0f,2.f);ck(restored.aim(eye,{0,0,-1},5.f)>=0,"aim actual restored cleric");
    std::string feedback;ck(restored.interact(true,false,eye,{},true,feedback)&&restored.trade_open()&&restored.trader()->profession==Village::Profession::Cleric,"actual cleric UI trade");
    Inventory inv;inv.set_mode(Game_Mode::Survival);ck(inv.add_resource(B::Emerald,4),"payment");
    ck(restored.trade(1,inv,feedback)&&restored.trade(1,inv,feedback),"two actual trades");
    ck(count(inv,B::Emerald)==0&&count(inv,Experience_Flask::item)==2&&!restored.trade(1,inv,feedback),"exact debit receipt; insufficient funds safe");
    Dropped_Item_Manager drops;
    ck(drops.spawn_thrown({Experience_Flask::item,1},{8.5f,9.0f,11.5f},{0,-5,0}),"actual projectile launch");
    std::vector<Thrown_Hit> impacts;
    for(int i=0;i<60&&impacts.empty();++i){
        drops.update(.05f,w,{30,7,30},1.8f,nullptr);
        impacts=drops.take_thrown_hits();
    }
    ck(impacts.size()==1&&impacts[0].type==Experience_Flask::item&&!impacts[0].hostile&&!impacts[0].entity&&drops.get_items().empty(),"exact single ground impact");
    const auto at=impacts[0].position;
    std::function<void()> commit;ck(drops.prepare_mob_rewards(at,{},7,commit)&&drops.get_items().empty(),"orb publication staged");
    commit();int total=0;for(const auto& item:drops.get_items()){ck(item.stack.type==B::Experience_Orb&&item.experience>0,"ordinary XP orbs only");total+=item.experience;}
    ck(total==7,"exact amount");
    std::cout<<"PASS 25 XP outcomes, actual workstation claim, saved cleric, two survival purchases, one physical impact and XP publication.\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
