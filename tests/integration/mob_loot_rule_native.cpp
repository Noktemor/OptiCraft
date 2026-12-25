#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/village/Village_System.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/items/Dropped_Item.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;namespace W=Wild_Mob_Save;namespace G=World_Game_Rules;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
static std::optional<W::Record> actor(Mobs_Update& mobs){
    std::stringstream out;mobs.save_wild(out);W::Store store;store.load(out);
    std::optional<W::Record> r;store.each([&](auto& v){if(v.custom_name=="Loot test")r=v;});return r;
}
static int xp(const Dropped_Item_Manager& d){int x=0;for(const auto& item:d.get_items())if(item.stack.type==B::Experience_Orb)x+=item.experience;return x;}
static void strike(Mobs_Update& mobs,Chunk_Manager& w,Mob_Player_View v,Dropped_Item_Manager& drops) {
    const auto r=actor(mobs);ck(r.has_value(),"owner resident");
    Mob_Interact_Input click;click.look_dir={0,0,-1};
    bool aim=false;
    for(float h:{1.35f,1.f,.6f,.3f,1.6f}){
        click.eye=r->position+glm::vec3(0,h,2.f);
        const auto hit=mobs.aim(click.eye,click.look_dir,4.f);
        const auto label=mobs.target_name_label();
        if(hit>=0&&label&&label->text=="Loot test"){aim=true;break;}
    }
    ck(aim,"aim named actor");
    click.left_click=true;click.block_targets_entity=true;click.projectile_damage=250.f;
    click.survival=true;click.world=&w;click.player=v;click.player.alive=true;click.player.position=click.eye;
    click.held_stack={B(95),1};click.held_stack.enchant_looting=3;
    (void)mobs.interact(click,drops);
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=std::filesystem::path(argv[1]);ck(std::filesystem::create_directory(path),"fresh root");
    World_File f(path/"world.json");World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    ck(f.save(s),"settings");auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,6,z,B::Stone);
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"floor");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    for(int i=0;i<1500&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(12,7,12);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    for(bool enabled:{false,true})for(int species=0;species<7;++species){
        W::Record r;r.group=species==0?W::Group::Hostile:species==1?W::Group::Pig:species==5?W::Group::Horse:species==6?W::Group::Fauna:W::Group::Passive;
        r.kind=species==0?unsigned(Hostile_Kind::Zombie):species==2?unsigned(Passive_Kind::Cow):species==3?unsigned(Passive_Kind::Sheep):species==4?unsigned(Passive_Kind::Chicken):species==6?unsigned(Aquatic::Kind::Rabbit):0u;
        r.tier=2;r.hp=1;r.position={10.5f,7,10.5f};r.custom_name="Loot test";
        if(species==0){Mob_Equipment gear;Item_Stack exact{B::Leather_Helmet,1,23};exact.custom_name="Owned helmet";exact.enchant_protection=1;exact.leather_color=0x0155aacc;ck(gear.equip_armor_from(exact),"seed recovered");W::capture_equipment(r,gear);}
        if(species==1)r.pig_saddle=W::Pig_Saddle::Worn;
        ck(W::valid(r),"valid actor");
        std::stringstream in;in<<W::v20_magic<<'\n';W::write(in,r,20);
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);mobs.load_wild(in);
        Dropped_Item_Manager drops;Mob_Player_View view;view.position={10.5f,7,13.5f};view.alive=false;view.survival=true;view.overworld=(species==6);view.night=true;view.natural_spawning=false;view.mob_loot=enabled;
        for(int i=0;i<5;++i)mobs.update_tick(.05f,view,w,drops);
        strike(mobs,w,view,drops);
        for(int i=0;i<60;++i)mobs.update_tick(.05f,view,w,drops);
        ck(!actor(mobs),"death complete regardless of rule");
        int recovered=0,generated=0;
        for(const auto& d:drops.get_items()){
            if(d.stack.type==B::Experience_Orb)continue;
            if(d.stack.custom_name=="Owned helmet"){
                ck(d.stack.type==B::Leather_Helmet&&d.stack.count==1&&d.stack.damage==23&&d.stack.enchant_protection==1&&d.stack.leather_color==0x0155aacc,"exact owned helmet");
                ++recovered;
            }else if(d.stack.type==B::Trail_Saddle){ck(d.stack.count==1,"exact saddle");++recovered;}
            else generated+=d.stack.count;
        }
        ck(recovered==(species<=1?1:0),"recovered gear independent of flag");
        ck(enabled?xp(drops)>0:xp(drops)==0&&generated==0,"generated loot/XP follow rule");
        if(enabled&&species>=1&&species!=6)ck(generated>0,"ordinary animal items generated");
        std::cout<<"mode "<<enabled<<" species "<<species<<" generated "<<generated<<" XP "<<xp(drops)<<" returned "<<recovered<<'\n';
        mobs.shutdown();
    }
    for(bool enabled:{false,true}){
        // Environmental sheep and potion-killed rabbit use separate death owners.
        for(int species=0;species<2;++species){
            W::Record r;r.group=species?W::Group::Fauna:W::Group::Passive;
            r.kind=species?unsigned(Aquatic::Kind::Rabbit):unsigned(Passive_Kind::Sheep);
            r.hp=1;r.position={10.5f,7,10.5f};r.custom_name="Loot test";
            std::stringstream in;in<<W::magic<<'\n';W::write(in,r);
            Mobs_Update m;m.set_hostiles_enabled(false);m.load_wild(in);
            Dropped_Item_Manager drops;Mob_Player_View v;v.position={10.5f,7,13.5f};v.alive=false;v.overworld=species!=0;v.natural_spawning=false;v.mob_loot=enabled;
            for(int i=0;i<5;++i)m.update_tick(.05f,v,w,drops);
            const auto a=actor(m);ck(bool(a),"environment owner");
            const auto pos=glm::ivec3(glm::floor(a->position));
            if(!species){
                ck(w.set_block_world(pos.x,pos.y,pos.z,B::Fire),"set contact fire");
                m.damage_environment(a->position,w,drops,false,enabled);
                w.set_block_world(pos.x,pos.y,pos.z,B::Air);
            }else{
                const Potion_Info potion{Status_Effect::Instant_Damage,0.f,0};
                (void)m.splash_potion(a->position+glm::vec3(0,.3f,0),2.f,potion,[](glm::vec3,glm::vec3){return true;},&drops,10,enabled);
            }
            ck(!actor(m),"environment or splash killed");
            ck(xp(drops)==0,"no environmental XP");
            if(!enabled)ck(drops.get_items().empty(),"environment generated loot suppressed");
            else if(!species)ck(!drops.get_items().empty(),"enabled sheep cooked loot");
            std::cout<<"environment/splash "<<enabled<<" species "<<species<<" items "<<drops.get_items().size()<<'\n';
            m.shutdown();
        }
        // Actual wild hunt (not the combat helper) must still kill prey.
        W::Record hunter;hunter.group=W::Group::Fauna;hunter.kind=unsigned(Aquatic::Kind::Wolf);hunter.hp=Aquatic::get(Aquatic::Kind::Wolf).hp;hunter.position={9.f,7,9.5f};hunter.custom_name="Hunter";
        W::Record prey;prey.group=W::Group::Passive;prey.kind=unsigned(Passive_Kind::Sheep);prey.hp=1;prey.position={10.2f,7,9.5f};prey.custom_name="Loot test";
        std::stringstream in;in<<W::magic<<'\n';W::write(in,hunter);W::write(in,prey);
        Mobs_Update m;m.set_hostiles_enabled(false);m.load_wild(in);
        Dropped_Item_Manager drops;Mob_Player_View v;v.position={15.5f,7,15.5f};v.overworld=true;v.survival=true;v.natural_spawning=false;v.mob_loot=enabled;
        bool killed=false;for(int i=0;i<240;++i){m.update_tick(.05f,v,w,drops);if(!actor(m)){killed=true;break;}}
        ck(killed&&xp(drops)==0,"wild wolf kill without XP");
        ck(enabled?!drops.get_items().empty():drops.get_items().empty(),"wild hunt generated loot policy");
        std::cout<<"wolf hunt "<<enabled<<" items "<<drops.get_items().size()<<'\n';
        m.shutdown();
    }
    // Pending guardian deaths are removed even outside resident chunks with rule off.
    Village_System owner;owner.deserialize("VILLAGE_1 100\nD 44 0 5000.5 240 8.5\nD 45 1 10.5 7 8.5\n");
    Dropped_Item_Manager guardian;ck(owner.collect_guardian_rewards(w,guardian,false)==2&&guardian.get_items().empty(),"suppressed guardian releases");
    ck(owner.collect_guardian_rewards(w,guardian,true)==0,"no deferred rewards reappear");
    std::cout<<"PASS 14 real defeats, exact owned armor/saddle, ordinary drop and XP gates, guardian pending-death suppression.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
