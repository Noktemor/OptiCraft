#include "mobs/Squid_Air.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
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
namespace fs=std::filesystem;namespace W=Wild_Mob_Save;using B=Block_Types;using K=Aquatic::Kind;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr V at{10.5f,7,10.5f},player{16.5f,7,16.5f};
static W::Record record(K kind,V p,std::string name,float hp){W::Record r;r.group=W::Group::Fauna;r.kind=unsigned(kind);r.position=p;r.hp=hp;r.custom_name=std::move(name);ck(W::valid(r),"valid fish record");return r;}
static std::optional<W::Record> actor(Mobs_Update& m){std::ostringstream o;m.save_wild(o);std::istringstream in(o.str());W::Store st;st.load(in);std::optional<W::Record> r;st.each([&](auto& x){if(x.custom_name=="Dry fixture")r=x;});return r;}
static void rules(){
    using S=Environmental_Death::Water_Space;float dry=0;
    for(int i=0;i<319;++i)ck(Squid_Air::step(dry,.05f,S::Dry)==0,"no early damage");
    auto before=dry;for(int i=0;i<1000;++i)ck(Squid_Air::step(dry,.05f,S::Unknown)==0&&dry==before,"unknown does not age");
    ck(Squid_Air::step(dry,.05f,S::Dry)==1,"first pulse after 320 ticks");
    for(int pulse=0;pulse<3;++pulse){for(int i=0;i<19;++i)ck(Squid_Air::step(dry,.05f,S::Dry)==0,"pulse cadence");ck(Squid_Air::step(dry,.05f,S::Dry)==1,"20 ticks");}
    ck(Squid_Air::step(dry,.05f,S::Wet)==0&&dry==0,"wet resets reserve");
    for(int i=0;i<319;++i)ck(Squid_Air::step(dry,.05f,S::Dry)==0,"refill exact");
    std::cout<<"PASS reserve, 20-tick damage interval, unknown pause and reset.\n";
}
static void pool(Chunk_Manager& w,bool water){for(int x=9;x<=11;++x)for(int z=9;z<=11;++z)for(int y=7;y<=9;++y){
    const auto desired=water?B::Water:B::Air;if(w.get_block_world(x,y,z)!=desired)ck(w.set_block_world(x,y,z,desired),"pool edit");
}}
static int loot(const Dropped_Item_Manager& d,K kind){int pieces=0;for(const auto& i:d.get_items()){ck(!i.experience,"environment no XP");ck(i.stack.type==(kind==K::Squid?B::Black_Dye:B::Raw_Fish),"correct natural item");pieces+=i.stack.count;}return pieces;}
static void native(Chunk_Manager& w){
    rules();
    for(auto k:{K::Fish,K::Squid})for(bool enabled:{false,true}){
        pool(w,true);std::stringstream in;in<<W::magic<<'\n';W::write(in,record(k,at,"Dry fixture",k==K::Squid?8.f:4.f));Mobs_Update m;m.set_hostiles_enabled(false);m.load_wild(in);Dropped_Item_Manager d;Mob_Player_View v;
        v.position=player;v.overworld=true;v.alive=false;v.natural_spawning=false;v.survival=true;v.sky_brightness=0;v.night=true;v.mob_loot=enabled;
        for(int i=0;i<4;++i)m.update_tick(.05f,v,w,d);ck(actor(m).has_value(),"wet fixture");
        pool(w,false);
        if(k==K::Squid){
            for(int i=0;i<200;++i)m.update_tick(.05f,v,w,d);auto a=actor(m);ck(a&&a->hp==8.f,"dry 10s without damage");
            pool(w,true);for(int i=0;i<8;++i)m.update_tick(.05f,v,w,d);ck(actor(m)&&actor(m)->hp==8.f,"rescued squid");
            pool(w,false);for(int i=0;i<319;++i)m.update_tick(.05f,v,w,d);ck(actor(m)&&actor(m)->hp==8.f,"full replenished reserve");
            m.update_tick(.05f,v,w,d);ck(actor(m)&&actor(m)->hp==6.f,"first exact real pulse");
            for(int p=0;p<2;++p){for(int i=0;i<20;++i)m.update_tick(.05f,v,w,d);ck(actor(m)&&actor(m)->hp==4.f-2.f*p,"exact later pulse");}
            for(int i=0;i<20;++i)m.update_tick(.05f,v,w,d);
        }else{for(int i=0;i<40;++i)m.update_tick(.05f,v,w,d);ck(actor(m).has_value(),"fish not premature");for(int i=0;i<50;++i)m.update_tick(.05f,v,w,d);}
        ck(!actor(m),"real dry death");int count=loot(d,k);ck(enabled?(k==K::Squid?count>=1&&count<=3:count==1):count==0,"dry loot rule");
        for(int i=0;i<20;++i)m.update_tick(.05f,v,w,d);ck(loot(d,k)==count,"no second reward");std::cout<<"kind "<<unsigned(k)<<" enabled "<<enabled<<" loot "<<count<<'\n';
    }
    {
        pool(w,false);std::stringstream in;in<<W::magic<<'\n';W::write(in,record(K::Squid,at,"Dry fixture",8));Mobs_Update m;m.set_hostiles_enabled(false);m.load_wild(in);Dropped_Item_Manager d;Mob_Player_View v;
        v.position=player;v.overworld=true;v.alive=false;v.natural_spawning=false;v.survival=true;v.mob_loot=true;
        for(int i=0;i<300;++i)m.update_tick(.05f,v,w,d);
        ck(actor(m)&&actor(m)->hp==8,"nearly empty reserve");
        // One shallow water cell intersects its body but is not a complete
        // three-dimensional swimming volume for the squid.
        ck(w.set_block_world(10,7,10,B::Water),"partial wet cell");for(int i=0;i<10;++i)m.update_tick(.05f,v,w,d);
        ck(actor(m)&&actor(m)->hp==8,"partial water prevents drying");
        pool(w,false);for(int i=0;i<319;++i)m.update_tick(.05f,v,w,d);ck(actor(m)&&actor(m)->hp==8,"partial contact reset");
        m.update_tick(.05f,v,w,d);ck(actor(m)&&actor(m)->hp==6,"next exact dry pulse");
    }
    {
        // Saved in air, no water to permit a normal swim spawn: restore must
        // still wake this existing owner rather than leave it indefinitely asleep.
        pool(w,false);std::stringstream in;in<<W::magic<<'\n';W::write(in,record(K::Squid,at,"Dry fixture",2));Mobs_Update m;m.set_hostiles_enabled(false);m.load_wild(in);Dropped_Item_Manager d;Mob_Player_View v;
        v.position=player;v.overworld=true;v.alive=false;v.natural_spawning=false;v.survival=true;v.mob_loot=true;
        for(int i=0;i<340;++i)m.update_tick(.05f,v,w,d);
        ck(!actor(m)&&loot(d,K::Squid)>=1,"saved dry squid wakes and dies");
    }
    std::cout<<"PASS real drain, refill, exact squid pulses, partial water, fish loot, disabled rules and dry restore.\n";
}
int main(int argc,char**argv)try{
    ck(argc>=3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");std::string mode=argv[1];fs::path root=argv[2];bool enabled=argc<4||std::string(argv[3])=="on";World_File f(root/"world.json");auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);auto key=gen->get_storage_key();
    if(mode=="verify"){
        std::ifstream wi(root/"wild_mobs.txt"),di(root/"dropped_items.txt");ck(bool(wi)&&bool(di),"saved owners");W::Store st;st.load(wi);int dead=0,wet=0;st.each([&](auto& r){if(r.custom_name.starts_with("Dry "))++dead;if(r.custom_name=="Wet squid"){ck(r.hp==8.f,"wet HP unchanged");++wet;}});ck(!dead&&wet==1,"dry owners gone, wet control alive");
        Dropped_Item_Manager d;ck(d.load(di),"saved drops");int dye=0,fish=0;for(const auto& i:d.get_items()){ck(!i.experience,"no XP");if(i.stack.type==B::Black_Dye)dye+=i.stack.count;if(i.stack.type==B::Raw_Fish)fish+=i.stack.count;}
        ck(enabled?(dye>=1&&dye<=3&&fish==1):dye==0&&fish==0,"actual dry rule");std::cout<<"PASS actual dry squid/fish, wet control; dye "<<dye<<" fish "<<fish<<" XP0.\n";return 0;
    }
    ck((mode=="native"||mode=="seed")&&fs::create_directories(root),"fresh");World_Settings s;s.name="Aquatic drying";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.difficulty=1;s.day_time=.75f;s.has_player_position=true;s.player_x=player.x;s.player_y=mode=="seed"?705.f:7.f;s.player_z=player.z;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Daylight,false);s.game_rules.set(World_Game_Rules::Rule::Mob_Loot,enabled);ck(f.save(s),"world");
    Chunk_Block_Grid g;int floor=mode=="seed"?0:6;for(int x=0;x<32;++x)for(int z=0;z<32;++z)g.set(x,floor,z,B::Stone);
    if(mode=="seed")for(int x=19;x<=23;++x)for(int z=19;z<=23;++z)for(int y=1;y<=3;++y)g.set(x,y,z,x==19||x==23||z==19||z==23?B::Stone:B::Water);
    ck(f.save_chunk(0,mode=="seed"?22:0,0,key,g)&&f.flush_chunks(key),"floor");
    if(mode=="seed"){std::ofstream out(root/"wild_mobs.txt");out<<W::magic<<'\n';W::write(out,record(K::Squid,{9.5f,705,9.5f},"Dry squid",2));W::write(out,record(K::Fish,{23.5f,705,9.5f},"Dry fish",4));W::write(out,record(K::Squid,{21.5f,705,21.5f},"Wet squid",8));ck(bool(out),"seed");return 0;}
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");native(w);
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
