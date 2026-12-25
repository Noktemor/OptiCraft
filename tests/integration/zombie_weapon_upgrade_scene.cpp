#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/hostile/Hostile_Mob.h"
#include "entities/items/Dropped_Item.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);
    if(argc==3){
        std::ifstream m(root/"wild_mobs_superflat.txt"),d(root/"dropped_items_superflat.txt");
        ck(bool(m)&&bool(d),"persistent owners");
        Wild_Mob_Save::Store store;store.load(m);unsigned zombie=0,skeleton=0;
        store.each([&](const auto& r){
            if(r.custom_name!="Ground zombie"&&r.custom_name!="Ground skeleton")return;
            Mob_Equipment gear;ck(Wild_Mob_Save::restore_equipment(r,gear),"equipment codec");
            const auto& weapon=gear.get(Mob_Equipment_Slot::MainHand);
            if(r.custom_name=="Ground zombie"){
                ck(weapon.type==B(100)&&weapon.custom_name=="Ground diamond"&&weapon.damage==13&&weapon.enchant_sharpness==2&&gear.recoverable_weapon,"exact named enchanted weapon received");++zombie;
            }else{
                ck(weapon.type==B(95)&&!gear.recoverable_weapon,"occupied natural weapon unchanged");++skeleton;
            }
        });ck(zombie==1&&skeleton==1,"exact persistent mobs");
        std::string magic;unsigned version,count;ck(bool(d>>magic>>version>>count)&&magic=="OC_DROPS"&&version==1,"drop header");
        unsigned remain=0,received=0,other=0,returned=0;
        while(count--){Dropped_Item i;ck(Dropped_Item_Codec::read(d,i),"drop record");
            if(i.stack.custom_name=="Ground diamond")received+=i.stack.count;
            if(i.stack.custom_name=="Ground blocked")remain+=i.stack.count;
            if(i.stack.custom_name=="Ground stone")other+=i.stack.count;
            if(i.stack.custom_name=="Ground old"){ck(i.stack.type==B(85)&&i.stack.damage==5,"old exact metadata");returned+=i.stack.count;}
        }
        ck(received==0&&remain==1&&other==1&&returned==1,"new item collected and old exact item returned once");
        std::cout<<"PASS durable exact stronger equipped weapon and old recovered weapon returned once.\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Ground weapon";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.has_player_position=true;s.player_x=8.5f;s.player_y=7.f;s.player_z=17.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);auto key=g.get_storage_key();Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    for(int x:{5,10}){
        for(auto d:std::array<glm::ivec2,4>{{{1,0},{-1,0},{0,1},{0,-1}}})for(int y=7;y<=9;++y)c.set(x+d.x,y,8+d.y,B::Stone);
        c.set(x,10,8,B::Stone);
    }
    ck(file.save_chunk(0,0,0,key,c)&&file.flush_chunks(key),"section");
    std::ofstream mobs(root/"wild_mobs_superflat.txt");mobs<<Wild_Mob_Save::magic<<'\n';
    for(unsigned i=0;i<2;++i){
        Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Hostile;r.kind=unsigned(Hostile_Kind::Zombie);r.tier=2;r.hp=20;r.position={5.5f+5.f*i,7,8.5f};r.yaw=180;
        r.custom_name=i?"Ground skeleton":"Ground zombie";Mob_Equipment gear;
        if(i)gear.set(Mob_Equipment_Slot::MainHand,{B(95),1});else{Item_Stack old{B(85),1};old.damage=5;old.custom_name="Ground old";ck(gear.equip_weapon_from(old),"old recovered weapon");}
        Wild_Mob_Save::capture_equipment(r,gear);Wild_Mob_Save::write(mobs,r);
    }
    ck(bool(mobs),"save mobs");mobs.close();
    Dropped_Item_Manager drops;
    auto add=[&](B type,const char* name,unsigned slot,int damage,uint32_t tint=0){
        Item_Stack stack{type,1};stack.custom_name=name;stack.damage=damage;stack.leather_color=tint;
        drops.spawn(stack,{5.50f+5.f*slot,7.03f,8.50f},{0,0,0},0.f);
    };
    {Item_Stack diamond{B(100),1};diamond.custom_name="Ground diamond";diamond.damage=13;diamond.enchant_sharpness=2;drops.spawn(diamond,{5.5f,7.03f,8.5f},{0,0,0},0.f);}
    add(B(1330),"Ground blocked",1,0);
    add(B::Stone,"Ground stone",1,0);
    std::ofstream output(root/"dropped_items_superflat.txt");drops.save(output);ck(bool(output),"save physical drops");
    std::cout<<"PASS fresh equipped control and physical weapon stacks.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
