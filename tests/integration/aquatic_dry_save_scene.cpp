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
static W::Record row(K kind,V p,std::string name,float hp,unsigned ticks=0){W::Record r;r.group=W::Group::Fauna;r.kind=unsigned(kind);r.position=p;r.hp=hp;r.custom_name=std::move(name);r.dry_ticks=uint16_t(ticks);ck(W::valid(r),"valid dry row");return r;}
static std::string snapshot(Mobs_Update& m){std::ostringstream o;m.save_wild(o);ck(bool(o),"save");return o.str();}
static std::optional<W::Record> actor(Mobs_Update& m){std::istringstream in(snapshot(m));W::Store s;s.load(in);std::optional<W::Record> r;s.each([&](auto& x){if(x.custom_name=="Dry fixture")r=x;});return r;}
static void rules(){
    unsigned count=0;
    for(auto k:{K::Fish,K::Squid})for(unsigned n=0;n<=(k==K::Fish?60u:319u);++n){
        auto r=row(k,at,"Name with \"quotes\"",2,n);std::ostringstream f,l;ck(W::write_fast_row(f,r,21),"fast row");W::write_legacy_row(l,r,21);
        ck(f.str()==l.str(),"byte equivalent rows");std::istringstream in(f.str());W::Record d;ck(W::read(in,d,21)&&d.dry_ticks==n&&d.custom_name==r.custom_name,"exact field roundtrip");++count;
        if(n){std::ostringstream old;W::write(old,r,20);ck(!old,"old writer rejects losing phase");}
    }
    auto fish=row(K::Fish,at,"fish",2,60);auto squid=row(K::Squid,at,"squid",2,319);
    auto invalid=fish;invalid.dry_ticks=61;ck(!W::valid(invalid),"fish bounds");invalid=squid;invalid.dry_ticks=320;ck(!W::valid(invalid),"squid bounds");invalid=squid;invalid.kind=unsigned(K::Rabbit);ck(!W::valid(invalid),"species gate");
    auto old=row(K::Squid,at,"old",2);std::ostringstream text;W::write(text,old,20);std::istringstream in(text.str());W::Record loaded;ck(W::read(in,loaded,20)&&!loaded.dry_ticks,"old phase defaults zero");
    W::Store s;s.add(fish);s.add(squid);ck(s.has_dry_ticks(),"counter add");std::ostringstream a,b;s.save_sleeping(a,21,[](auto&){return true;});s.save_sleeping(b,21,[](auto&){return true;});ck(a.str()==b.str(),"cached exact phase");
    s.remove_if([](auto& r){return r.kind==unsigned(K::Fish);});ck(s.has_dry_ticks(),"remaining sleeping");
    s.wake(at,32,16,[](auto&){return true;});ck(!s.has_dry_ticks()&&!s.count(),"wake clears count");
    std::cout<<"PASS "<<count<<" valid exact rows, format/counter/cache/invalid checks.\n";
}
static void native(Chunk_Manager& w){
    rules();
    for(auto k:{K::Fish,K::Squid}){
        std::string bytes;unsigned ticks=0;
        Mob_Player_View v;v.position=player;v.overworld=true;v.alive=false;v.natural_spawning=false;v.survival=true;v.night=true;v.mob_loot=true;
        {
            std::stringstream in;in<<W::magic<<'\n';W::write(in,row(k,at,"Dry fixture",k==K::Squid?2.f:4.f));Mobs_Update m;m.set_hostiles_enabled(false);m.load_wild(in);Dropped_Item_Manager d;
            for(int i=0;i<(k==K::Fish?35:290);++i)m.update_tick(.05f,v,w,d);
            auto a=actor(m);ck(a&&a->dry_ticks>0,"active phase");ticks=a->dry_ticks;bytes=snapshot(m);ck(bytes.starts_with(W::v21_magic),"adaptive v21 while drying");
            std::cout<<"before reopen "<<unsigned(k)<<" ticks "<<ticks<<'\n';
        }
        Mobs_Update restored;restored.set_hostiles_enabled(false);std::istringstream in(bytes);restored.load_wild(in);Dropped_Item_Manager d;
        ck(actor(restored)&&actor(restored)->dry_ticks==ticks,"sleep preserves phase before waking");
        // Move the player away, do not awaken this record; time does not pass.
        auto far=v;far.position+=V(1000,0,1000);for(int i=0;i<100;++i)restored.update_tick(.05f,far,w,d);
        ck(actor(restored)&&actor(restored)->dry_ticks==ticks,"distant frozen");
        // Establish the exact first live increment (restore scheduling can lag
        // a tick). Thereafter the lethal tick is exactly the remaining budget.
        unsigned observed=ticks;for(int i=0;i<30&&observed==ticks;++i){restored.update_tick(.05f,v,w,d);auto a=actor(restored);ck(a.has_value(),"wake before lethal");observed=a->dry_ticks;}
        ck(observed==ticks+1,"resume from stored tick rather than reset");
        const unsigned lethal=k==K::Fish?60:320;
        for(unsigned n=observed;n+1<lethal;++n){restored.update_tick(.05f,v,w,d);auto a=actor(restored);ck(a&&a->dry_ticks==n+1,"exact remaining tick");}
        restored.update_tick(.05f,v,w,d);ck(!actor(restored),"lethal exactly at restored phase");int pieces=0;for(const auto& i:d.get_items()){ck(!i.experience&&i.stack.type==(k==K::Fish?B::Raw_Fish:B::Black_Dye),"correct uncredited item");pieces+=i.stack.count;}
        ck(pieces>0,"restored natural reward");
        std::cout<<"PASS resumed "<<unsigned(k)<<" from "<<ticks<<" to "<<lethal<<" pieces "<<pieces<<'\n';
    }
}
int main(int argc,char**argv)try{
    ck(argc>=3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");std::string mode=argv[1];fs::path root=argv[2];bool enabled=argc<4||std::string(argv[3])=="on";World_File f(root/"world.json");auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);auto key=gen->get_storage_key();
    if(mode=="verify"){
        std::ifstream wi(root/"wild_mobs.txt"),di(root/"dropped_items.txt");ck(bool(wi)&&bool(di),"saved owners");W::Store st;st.load(wi);int dead=0,wet=0;st.each([&](auto& r){if(r.custom_name.starts_with("Dry "))++dead;if(r.custom_name=="Wet squid"){ck(r.hp==8.f&&!r.dry_ticks,"wet refills persisted air");++wet;}});ck(!dead&&wet==1,"dry owners gone wet control alive");
        Dropped_Item_Manager d;ck(d.load(di),"saved drops");int dye=0,fish=0;for(const auto& i:d.get_items()){ck(!i.experience,"no XP");if(i.stack.type==B::Black_Dye)dye+=i.stack.count;if(i.stack.type==B::Raw_Fish)fish+=i.stack.count;}
        ck(enabled?(dye>=1&&dye<=3&&fish==1):dye==0&&fish==0,"restored dry rule");std::cout<<"PASS actual restored nearly expired phase and wet reset; dye "<<dye<<" fish "<<fish<<" XP0.\n";return 0;
    }
    ck((mode=="native"||mode=="seed")&&fs::create_directories(root),"fresh");World_Settings s;s.name="Aquatic drying save";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.difficulty=1;s.day_time=.75f;s.has_player_position=true;s.player_x=player.x;s.player_y=mode=="seed"?705.f:7.f;s.player_z=player.z;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Daylight,false);s.game_rules.set(World_Game_Rules::Rule::Mob_Loot,enabled);ck(f.save(s),"world");
    Chunk_Block_Grid g;int floor=mode=="seed"?0:6;for(int x=0;x<32;++x)for(int z=0;z<32;++z)g.set(x,floor,z,B::Stone);
    if(mode=="seed")for(int x=19;x<=23;++x)for(int z=19;z<=23;++z)for(int y=1;y<=3;++y)g.set(x,y,z,x==19||x==23||z==19||z==23?B::Stone:B::Water);
    ck(f.save_chunk(0,mode=="seed"?22:0,0,key,g)&&f.flush_chunks(key),"floor");
    if(mode=="seed"){std::ofstream out(root/"wild_mobs.txt");out<<W::v21_magic<<'\n';W::write(out,row(K::Squid,{9.5f,705,9.5f},"Dry squid",2,310),21);W::write(out,row(K::Fish,{23.5f,705,9.5f},"Dry fish",4,50),21);W::write(out,row(K::Squid,{21.5f,705,21.5f},"Wet squid",8,319),21);ck(bool(out),"seed");return 0;}
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");native(w);
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
