#include "mobs/Mobs_Update.h"
#include "mobs/Owned_Animal_Save.h"
#include "entities/items/Dropped_Item.h"
#include <sstream>
#include "physics/Surface_Drag.h"
#include "physics/Soul_Sand_Surface.h"
#include "entities/player/Player.h"
#include "physics/Raycast.h"
#include "mobs/navigation/Navigation_System.h"
#include "mobs/village/Village_System.h"
#include "entities/animals/Pig.h"
#include "entities/animals/Horse.h"
#include "entities/animals/Passive_Animal.h"
#include "entities/hostile/Hostile_Mob.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <thread>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using V=glm::vec3;using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr V a{8.5f,7.f,8.5f},b{24.5f,7.f,8.5f};
static constexpr float dt=.05f;
static B tested_surface=B::Soul_Sand;
static float expected_feet=6.876f,expected_factor=.4f;
static float dxz(V v){return glm::length(glm::vec2(v.x,v.z));}
template<class Actor,class Tick>
static void pair_test(const char* label,Actor& normal,Actor& slow,Tick tick){
    for(int i=0;i<6;++i){tick(normal);tick(slow);} // settle after first physical contact
    const auto p=normal.get_position(),q=slow.get_position();
    float base=0.f,drag=0.f,base_expected=0.f,drag_expected=0.f;
    for(int i=0;i<20;++i){
        auto u=normal.get_position(),v=slow.get_position();
        tick(normal);tick(slow);
        base+=dxz(normal.get_position()-u);drag+=dxz(slow.get_position()-v);
        if constexpr(requires(Actor& x){x.get_speed();}){
            base_expected+=normal.get_speed()*dt;drag_expected+=slow.get_speed()*dt;
        }
    }
    std::cout<<label<<" normal "<<base<<" tested surface "<<drag<<" ratio "<<drag/base<<'\n';
    if constexpr(requires(Actor& x){x.get_speed();}){
        // Horse temperaments have different energy/acceleration. Normalize by
        // each actor's own unscaled commanded velocity, not the other horse.
        std::cout<<"normalized travel "<<base/base_expected<<" / "<<drag/drag_expected<<'\n';
        ck(base>.20f&&std::abs(base/base_expected-1.f)<.02f&&std::abs(drag/drag_expected-expected_factor)<.02f,"equine actual speed factor");
    }else ck(base>.20f&&std::abs(drag/base-expected_factor)<.03f,"ordinary grounded locomotion ratio");
    ck(std::abs(normal.get_position().y-p.y)<.05f&&std::abs(slow.get_position().y-q.y)<.05f,"no vertical speed change");
    std::cout<<"feet "<<normal.get_position().y<<" / "<<slow.get_position().y<<'\n';
    ck(std::abs(normal.get_position().y-7.001f)<.035f&&std::abs(slow.get_position().y-expected_feet)<.035f,"physical ordinary and soul sand support");
}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    if(argc==3){
        const std::string mode=argv[2];
        ck(mode=="path"||mode=="farmland"||mode=="slime","known tested surface");
        tested_surface=mode=="path"?B::Tamped_Path:mode=="farmland"?B::Farmland:B::Slime_Block;
        expected_feet=mode=="slime"?7.001f:6.9385f;expected_factor=mode=="slime"?.4f:1.f;
    }
    const auto root=std::filesystem::absolute(argv[1]);ck(std::filesystem::create_directories(root),"fresh world");
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);
    World_File f(root/"world.json");World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";ck(f.save(s),"world");
    Chunk_Block_Grid grid;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,y==6&&x>=16?tested_surface:B::Stone);
    const auto key=gen->get_storage_key();ck(f.save_chunk(0,0,0,key,grid)&&f.flush_chunks(key),"section");
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    auto deadline=std::chrono::steady_clock::now()+40s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<deadline){w.update_player_position(16,7,16);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    ck(Surface_Drag::ground(w,a,true)==1&&Surface_Drag::ground(w,b,true)==expected_factor,"known support");
    ck(Surface_Drag::ground(w,b,false)==1&&Surface_Drag::ground(w,{100000,7,100000},true)==1,"air and unknown neutral");
    if(argc==3&&tested_surface!=B::Slime_Block){
        const auto hit=Raycast::cast({24.5f,9.f,8.5f},{0,-1,0},5.f,w);
        ck(hit.hit&&hit.block_type==tested_surface&&hit.has_box&&hit.block_y==6&&hit.place_y==7&&
           std::abs(hit.box_hi.y-6.9375f)<.001f&&std::abs(hit.distance-2.0625f)<.001f,"precise top ray and placement cell");
    }
    {
        using C=Soul_Sand_Surface::Cell;
        const auto fits=[](float){return true;};
        const auto surface=[](C c,auto fits){return Soul_Sand_Surface::surface(.5f,.5f,8.f,6.f,.24f,[&](int,int y,int)->std::optional<C>{return y==6?c:C::Empty;},fits);};
        ck(surface(C::Sand,fits)==6.875f&&surface(C::Low_Soil,fits)==6.9375f&&!surface(C::Solid,fits),"exact fractional surface, ordinary untouched");
        ck(!Soul_Sand_Surface::surface(.5f,.5f,8,6,.24f,[](int,int,int)->std::optional<C>{return {};},fits),"unloaded contact refused");
        ck(!surface(C::Sand,[](float){return false;}),"blocked body refused");
        const auto mixed=Soul_Sand_Surface::surface(.98f,.5f,7.f,6.9f,.24f,[&](int x,int y,int)->std::optional<C>{
            return y==6?(x==0?C::Sand:C::Low_Soil):C::Empty;
        },fits);
        ck(mixed==6.9375f,"mixed highest contact even inside thin top band");
    }
    {
        Player p,q;p.set_position(a+V(0,2,0));q.set_position(b+V(0,tested_surface==B::Slime_Block?0.f:2.f,0));p.set_fall_damage_enabled(true);q.set_fall_damage_enabled(true);
        for(int i=0;i<55;++i){p.update(dt,w);q.update(dt,w);}
        std::cout<<"player feet "<<p.get_position().y<<" / "<<q.get_position().y<<'\n';
        ck(p.is_on_ground()&&q.is_on_ground()&&std::abs(p.get_position().y-7.f)<.04f&&std::abs(q.get_position().y-expected_feet)<.025f,"real player settles 1/8 lower");
        q.set_position({16.7f,tested_surface==B::Slime_Block?7.f:9.f,8.5f});for(int i=0;i<35;++i)q.update(dt,w);
        for(int i=0;i<50;++i){q.set_movement_input({0,-1,false,false,false},{0,0,-1},{1,0,0});q.update(dt,w);}
        ck(q.get_position().x<15.f&&std::abs(q.get_position().y-7.f)<.05f,"player steps onto full block from sand");
    }
    if(tested_surface==B::Slime_Block){
        ck(Surface_Drag::factor(B::Slime_Block,true)==1.f&&Surface_Drag::factor(B::Soul_Sand,true)==.4f,"sneaking bypasses slime only");
        for(bool sneak:{false,true}){
            Player p,q;p.set_position(a);q.set_position(b);p.set_fall_damage_enabled(true);q.set_fall_damage_enabled(true);
            for(int i=0;i<8;++i){p.update(dt,w);q.update(dt,w);}
            const auto p0=p.get_position(),q0=q.get_position();
            for(int i=0;i<20;++i){
                p.set_movement_input({1,0,false,sneak,false},{0,0,1},{1,0,0});q.set_movement_input({1,0,false,sneak,false},{0,0,1},{1,0,0});
                p.update(dt,w);q.update(dt,w);
            }
            const auto normal=dxz(p.get_position()-p0),slime=dxz(q.get_position()-q0);
            std::cout<<"player sneak "<<sneak<<" stone "<<normal<<" slime "<<slime<<" ratio "<<slime/normal<<'\n';
            ck(normal>.1f&&std::abs(slime/normal-(sneak?1.f:.4f))<.03f,"actual walking and sneaking");
        }
    }
    {
        Dropped_Item_Manager drops;drops.spawn({B::Stone,1},b+V(0,2,0),V(0));
        for(int i=0;i<(tested_surface==B::Slime_Block?300:80);++i)drops.update(dt,w,{8,7,8},1.8f,nullptr);
        ck(drops.get_items().size()==1,"item preserved");
        std::cout<<"item feet "<<drops.get_items()[0].position.y<<'\n';
        ck(std::abs(drops.get_items()[0].position.y-(expected_feet-.001f))<.04f,"item settles in sand");
    }
    {
        Pig p("normal",a),q("slow",b);
        const auto tick=[&](Pig& x){x.seek_towards(x.get_position()+V(0,0,10));x.update(dt,w);};
        pair_test("pig",p,q,tick);
    }
    {
        Pig p("normal",a),q("slow",b);p.set_saddled(true);q.set_saddled(true);
        const auto tick=[&](Pig& x){x.update(dt,w,nullptr,{true,true,{0,0,1}});};
        pair_test("mounted pig",p,q,tick);
    }
    {
        Passive_Animal p(Passive_Kind::Cow,"normal",a),q(Passive_Kind::Cow,"slow",b);
        const auto tick=[&](Passive_Animal& x){x.seek_towards(x.get_position()+V(0,0,10));x.update(dt,w);};
        pair_test("cow",p,q,tick);
    }
    {
        Hostile_Mob p(Hostile_Kind::Zombie,"normal",a,2,false),q(Hostile_Kind::Zombie,"slow",b,2,false);
        const auto tick=[&](Hostile_Mob& x){Hostile_Context c;c.player_seen=true;c.player_position=x.get_position()+V(0,0,12);x.alert(c.player_position);x.update(dt,w,c);};
        pair_test("zombie",p,q,tick);
    }
    for(bool mounted:{false,true}){
        Horse p("normal",a),q("slow",b);
        for(Horse* x:{&p,&q}){
            x->restore_tamed(20,0,{},B::Air,B::Air,B::Air);
            if(mounted)ck(x->equip_saddle()&&x->mount(),"saddled mount");
        }
        const auto tick=[&](Horse& x){Horse_Context c;c.player_alive=false;Horse_Ride_Input in;
            if(mounted){in.wish_dir={0,0,1};in.throttle=1;}else x.seek_towards(x.get_position()+V(0,0,10));
            x.update(dt,w,c,in);};
        pair_test(mounted?"mounted horse":"horse",p,q,tick);
    }
    {
        Mobs_Update owner;Dropped_Item_Manager drops;Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Passive;r.kind=unsigned(Passive_Kind::Cow);r.position={24.5f,expected_feet,8.5f};r.hp=10;r.custom_name="Saved shallow cow";
        std::stringstream input;input<<Wild_Mob_Save::magic<<'\n';Wild_Mob_Save::write(input,r);owner.load_wild(input);
        Mob_Player_View view;view.position=b;view.survival=false;view.natural_spawning=false;view.overworld=false;
        for(int i=0;i<12&&owner.debug_counts().passive==0;++i)owner.update_tick(dt,view,w,drops);
        ck(owner.debug_counts().passive==1,"saved shallow body can wake from persistent owner");
    }
    auto pet_move=[&](V origin){
        Mobs_Update mobs;Dropped_Item_Manager drops;
        Pet_Save::Record r;r.kind=Aquatic::Kind::Wolf;r.position=origin;r.health=Aquatic::get(r.kind).hp;r.state.tamed=true;r.custom_name="Surface wolf";
        std::stringstream input;input<<Pet_Save::magic<<'\n';Pet_Save::write(input,r);ck(mobs.load_pets(input),"pet owner");
        Mob_Player_View view;view.position=origin+V(0,0,7);view.overworld=true;view.survival=false;view.spawn_radius=16;
        for(int i=0;i<20;++i)mobs.update_tick(dt,view,w,drops);
        std::stringstream saved;mobs.save_pets(saved);std::optional<V> pos;
        ck(Owned_Animal_Save::read_all(saved,[&](const auto& p){if(p.custom_name==r.custom_name)pos=p.position;},[](const auto&){}),"pet owner state");
        ck(pos.has_value(),"wolf retained");
        ck(std::abs(pos->y-(origin.x>=16?expected_feet:7.f))<.025f,"pet exact shallow surface");
        return dxz(*pos-origin);
    };
    const float wolf_base=pet_move(a),wolf_drag=pet_move(b);
    std::cout<<"tamed wolf normal "<<wolf_base<<" tested surface "<<wolf_drag<<" ratio "<<wolf_drag/wolf_base<<'\n';
    ck(wolf_base>.2f&&std::abs(wolf_drag/wolf_base-expected_factor)<.03f,"land fauna owner speed factor");
    Mob_Nav::System nav;
    ck(nav.passable(w,{24.5f,expected_feet,8.5f},.65f,.95f,Mob_Nav::Travel::Ground),"physical navigation support");
    ck(nav.passable(w,{15.95f,expected_feet,8.5f},.65f,.95f,Mob_Nav::Travel::Ground)==(tested_surface==B::Slime_Block),"mixed support accepts only full height");
    {
        Mobs_Update mobs;Dropped_Item_Manager drops;Pet_Save::Record r;r.kind=Aquatic::Kind::Wolf;r.position={17.5f,expected_feet,15.5f};r.health=Aquatic::get(r.kind).hp;r.state.tamed=true;r.custom_name="Crossing wolf";
        std::stringstream input;input<<Pet_Save::magic<<'\n';Pet_Save::write(input,r);ck(mobs.load_pets(input),"shallow pet reopen");
        Mob_Player_View view;view.position={10.5f,7,15.5f};view.overworld=false;view.survival=false;view.natural_spawning=false;
        for(int i=0;i<150;++i)mobs.update_tick(dt,view,w,drops);
        std::stringstream saved;mobs.save_pets(saved);std::optional<V> pos;
        ck(Owned_Animal_Save::read_all(saved,[&](const auto&p){if(p.custom_name==r.custom_name)pos=p.position;},[](const auto&){}),"pet saved");
        ck(pos&&pos->x<15.f&&std::abs(pos->y-7.f)<.025f,"pet crosses shallow-to-full seam after reopening");
    }
    {
        Village_System village;village.deserialize("VILLAGE_1 100\nR 41 24.5 7 13.5 0 0 0 0 0 0 0 0 0 600 20 0 \"\"\nG 42 24.5 7 18.5 24.5 7 18.5 100 \"\" 1\n");
        const std::vector<V> none;
        for(int i=0;i<12;++i)village.tick(dt,{24.5f,7,15.5f},false,w,nav,none,[](auto,float,float){return false;});
        std::istringstream in(village.serialize());std::string line;unsigned count=0;
        while(std::getline(in,line)){std::istringstream row(line);std::string tag;unsigned id;float x,y,z;if(row>>tag>>id>>x>>y>>z&&(tag=="R"||tag=="G")){++count;std::cout<<tag<<" feet "<<y<<'\n';ck(std::abs(y-expected_feet)<.025f,"village owner physical surface");}}
        ck(count==2,"both village owners retained");
    }
    std::cout<<"PASS seven locomotion paths, pet boundary, village owners, navigation and resident/air/unknown controls\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
