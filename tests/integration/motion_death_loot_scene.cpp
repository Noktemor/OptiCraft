#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Motion_Death.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <chrono>
#include <thread>
namespace fs=std::filesystem;namespace W=Wild_Mob_Save;using B=Block_Types;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr V player{16.5f,7,15.5f};
static W::Record row(int kind,V p,const char* name,bool baby=false){
    W::Record r;r.group=kind==0?W::Group::Pig:kind==4?W::Group::Horse:W::Group::Passive;
    r.kind=kind==1?unsigned(Passive_Kind::Cow):kind==2?unsigned(Passive_Kind::Sheep):kind==3?unsigned(Passive_Kind::Chicken):0;
    r.hp=1;r.position=p;r.custom_name=name;if(baby)r.breeding.make_baby();return r;
}
static bool living(const Mobs_Update& m,const std::string& name){
    std::ostringstream o;m.save_wild(o);std::istringstream in(o.str());W::Store st;st.load(in);bool found=false;st.each([&](auto& r){if(r.custom_name==name)found=true;});return found;
}
static constexpr std::array meat{B::Raw_Porkchop,B::Raw_Beef,B::Raw_Mutton,B::Raw_Chicken,B::Raw_Horse_Meat};
static void native(Chunk_Manager& w){
    Pig p("admission failure",player);p.restore_wild(1,0,{});Motion_Death ticket;ticket.begin(true);ticket.damage(p,20);
    ck(!p.is_dying()&&p.get_health()==1&&ticket.pending(),"worker does not commit lethal damage");
    auto reject=[](){return false;};ck(!p.take_drowning_damage(ticket.take(),Death_Admission::from(reject))&&!p.is_dying()&&p.get_health()==1&&!ticket.pending(),"failed serial reservation leaves living owner");
    unsigned cases=0;
    for(int species:{0,1,2,3,4})for(int condition:{0,1,2}){
        const bool baby=condition==1;const bool enabled=condition!=2;const auto r=row(species,{10.5f,20,10.5f},"Motion victim",baby);
        std::stringstream in;in<<W::magic<<'\n';W::write(in,r);Mobs_Update m;m.set_hostiles_enabled(false);m.load_wild(in);Dropped_Item_Manager d;
        Mob_Player_View v;v.position=player;v.alive=false;v.overworld=true;v.natural_spawning=false;v.survival=true;v.spawn_radius=32;v.mob_loot=enabled;
        for(int n=0;n<120;++n){m.update_tick(.05f,v,w,d);m.update_frame(.05f,v,[](V){return false;},w,&d);}
        ck(living(m,"Motion victim")==(species==3),"chicken survives fall; others die");
        int count=0,xp=0,natural=0;for(auto& i:d.get_items()){xp+=i.experience;if(i.stack.type==meat[species])count+=i.stack.count;if(!i.experience)natural+=i.stack.count;}
        ck(!xp&&(species!=3&&enabled&&!baby?count>0:natural==0),"fall age/rule/no XP");
        std::cout<<"fall "<<species<<" case "<<condition<<" meat "<<count<<'\n';++cases;
    }
    {
        auto r=row(0,{20.5f,7,16.5f},"Drowning victim");
        std::stringstream in;in<<W::magic<<'\n';W::write(in,r);Mobs_Update m;m.set_hostiles_enabled(false);m.load_wild(in);Dropped_Item_Manager d;
        Mob_Player_View v;v.position=player;v.alive=false;v.overworld=true;v.natural_spawning=false;v.survival=true;v.spawn_radius=32;v.mob_loot=true;
        for(int n=0;n<800&&living(m,"Drowning victim");++n)m.update_tick(.05f,v,w,d);
        ck(!living(m,"Drowning victim"),"real drowning committed");int count=0;for(auto& i:d.get_items()){ck(!i.experience,"drowning no XP");if(i.stack.type==B::Raw_Porkchop)count+=i.stack.count;}ck(count>0,"drowning natural loot");
    }
    std::cout<<"PASS "<<cases<<" fall cases plus real drowning and denied admission.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");std::string mode=argv[1];fs::path root=argv[2];World_File f(root/"world.json");auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);auto key=gen->get_storage_key();
    if(mode=="verify"){
        std::ifstream wi(root/"wild_mobs_superflat.txt"),di(root/"dropped_items_superflat.txt");ck(bool(wi)&&bool(di),"saved owners");W::Store st;st.load(wi);unsigned alive=0;st.each([&](auto& r){if(r.custom_name.starts_with("Fall "))++alive;});ck(!alive,"all three fall deaths");
        Dropped_Item_Manager d;ck(d.load(di),"saved drops");int pork=0,horse=0;for(auto& i:d.get_items()){
            ck(!i.experience,"environment xp zero");if(i.stack.type==B::Raw_Porkchop){ck(i.position.x<14,"baby pig no pork");pork+=i.stack.count;}if(i.stack.type==B::Raw_Horse_Meat)horse+=i.stack.count;
        }ck(pork&&horse,"adult fall meat");std::cout<<"PASS actual fall adult pork "<<pork<<" horse "<<horse<<" baby none.\n";return 0;
    }
    ck((mode=="native"||mode=="seed")&&fs::create_directories(root),"fresh");World_Settings s;s.name="Motion death loot";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
    Chunk_Block_Grid g;for(int x=0;x<32;++x)for(int z=0;z<32;++z)g.set(x,6,z,B::Stone);
    if(mode=="native"){for(int x=19;x<=21;++x)for(int z=15;z<=17;++z){for(int y=7;y<=9;++y)g.set(x,y,z,(x==20&&z==16)?B::Water:B::Stone);g.set(x,10,z,B::Stone);}}
    ck(f.save_chunk(0,0,0,key,g)&&f.flush_chunks(key),"grid");
    if(mode=="seed"){std::ofstream out(root/"wild_mobs_superflat.txt");out<<W::magic<<'\n';W::write(out,row(0,{8.5f,20,8.5f},"Fall adult pig"));W::write(out,row(0,{18.5f,20,8.5f},"Fall young pig",true));W::write(out,row(4,{24.5f,20,8.5f},"Fall horse"));ck(bool(out),"seed");return 0;}
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"loaded");native(w);
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
