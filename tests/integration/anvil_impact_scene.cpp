#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Block_Entity_Store.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/player/Inventory.h"
#include "entities/items/Dropped_Item.h"
#include "mobs/Wild_Mob_Save.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <sstream>
using B=Block_Types;using E=Block_Entity_Type;namespace W=Wild_Mob_Save;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==4&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1],kind=argv[2];const std::filesystem::path p=argv[3];
    ck(kind=="bare"||kind=="helmet"||kind=="creative","mode");
    World_Generator g("Classic",31337,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    const auto key=g.get_storage_key();World_File file(p/"world.json");World_Settings s;Chunk_Block_Grid b;
    if(mode=="verify"){
        ck(file.load(s)&&s.player_vitals,"vitals");
        const int expected=kind=="bare"?12:kind=="helmet"?14:20;
        ck(s.player_vitals->health==expected,"exact player health after one five-block impact");
        ck(file.load_chunk(0,22,0,key,b),"saved arena");
        ck(b.get(16,1,16)==B::Chipped_Anvil&&b.get(12,1,16)==B::Damaged_Anvil&&b.get(22,1,16)==B::Air,"three landing wear transitions");
        ck(b.get_meta(16,1,16)==3&&b.get_meta(12,1,16)==1,"orientation preserved after wear");
        std::ifstream input(p/"inventory.txt");ck(bool(input),"inventory");
        std::string bytes{std::istreambuf_iterator<char>(input),{}};Inventory inv;inv.set_mode(Game_Mode::Survival);inv.deserialize(bytes);
        if(kind=="helmet"){
            const auto head=inv.get_armor_slot(0);ck(head.type==B::Iron_Helmet&&head.damage==8,"helmet takes only raw impact wear");
            ck(inv.get_armor_slot(1).type==B::Iron_Chestplate&&inv.get_armor_slot(1).damage==0,"chestplate unaltered");
        }
        std::ifstream mobs(p/"wild_mobs.txt");ck(bool(mobs),"wild mobs");W::Store store;store.load(mobs);bool hit=false,safe=false;
        store.each([&](const auto& r){
            if(r.custom_name=="Anvil pig"){ck(r.hp==2,"pig takes 8 damage");hit=true;}
            if(r.custom_name=="Control pig"){ck(r.hp==10,"nonoverlapping pig unaffected");safe=true;}
        });ck(hit&&safe,"both real animals saved");
        std::ifstream village(p/"villagers.txt");ck(bool(village),"village save");
        bool resident_hit=false,resident_safe=false;
        for(std::string line;std::getline(village,line);){
            std::istringstream row(line);char kind;unsigned id;
            if(!(row>>kind>>id)||kind!='R')continue;
            float x,y,z,age,hp;int prof,hx,hy,hz,has_home,jx,jy,jz,has_job;
            if(!(row>>x>>y>>z>>prof>>hx>>hy>>hz>>has_home>>jx>>jy>>jz>>has_job>>age>>hp))continue;
            if(id==1){ck(hp==12.f,"resident hit once");resident_hit=true;}
            if(id==2){ck(hp==20.f,"resident control unaffected");resident_safe=true;}
        }
        ck(resident_hit&&resident_safe,"both villagers saved");
        Block_Entity_Map entities;ck(Block_Entity_Store::load(p/("block_entities_"+key+".json"),entities),"containers saved");
        ck(!entities.contains({22,705,16})&&!entities.contains({22,710,16}),"broken anvil no remaining owner");
        std::ifstream in(p/"dropped_items.txt");ck(bool(in),"drops save");
        std::string magic;unsigned version=0,count=0;ck(bool(in>>magic>>version>>count)&&magic=="OC_DROPS"&&version==1,"drops header");
        unsigned iron=0;while(count--){Dropped_Item d;ck(Dropped_Item_Codec::read(in,d),"drop record");
            if(d.stack.type==B::Iron_Ingot)iron+=d.stack.count;}
        ck(iron==5,"one exact five-ingot spill on destroyed anvil");
        std::cout<<"PASS player HP "<<expected<<", pig HP 2, control HP 10, villager 12/control20, all three anvil wear stages and exact spill.\n";return 0;
    }
    ck(mode=="seed"&&!std::filesystem::exists(p)&&std::filesystem::create_directories(p),"fresh world");
    s.name="Anvil impact";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;
    s.dimension="overworld";s.game_mode=kind=="creative"?"creative":"survival";s.has_player_position=true;
    s.player_x=16.5f;s.player_y=705.f;s.player_z=16.5f;s.day_time=.25;
    s.player_vitals=Player_Vitals::State{};s.player_vitals->food=16;s.player_vitals->saturation=0.f;
    ck(file.save(s),"settings");
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    // One-cell pens prevent the animals from wandering off before impact.
    for(auto at:{glm::ivec2{12,16},glm::ivec2{16,16},glm::ivec2{19,16},glm::ivec2{10,20},glm::ivec2{13,20}})for(auto d:{glm::ivec2{1,0},glm::ivec2{-1,0},glm::ivec2{0,1},glm::ivec2{0,-1}})
        for(int y:{1,2})b.set(at.x+d.x,y,at.y+d.y,B::Stone);
    b.set(16,6,16,B::Anvil);b.set_meta(16,6,16,3);
    b.set(12,6,16,B::Chipped_Anvil);b.set_meta(12,6,16,1);
    b.set(22,6,16,B::Damaged_Anvil);b.set(10,6,20,B::Anvil);
    ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"platform");
    Block_Entity_Map entities;auto filled=Block_Entity::make(E::Anvil);filled.slots[1]={B::Iron_Ingot,5};entities.emplace(glm::ivec3{22,710,16},std::move(filled));
    ck(Block_Entity_Store::save(p/("block_entities_"+key+".json"),entities),"seed spill");
    std::ofstream mobs(p/"wild_mobs.txt");mobs<<W::magic<<'\n';
    for(int x:{12,19}){W::Record r;r.group=W::Group::Pig;r.kind=0;r.hp=10;r.position={float(x)+.5f,705.f,16.5f};r.custom_name=x==12?"Anvil pig":"Control pig";W::write(mobs,r);}
    ck(bool(mobs),"seed animals");
    std::ofstream village(p/"villagers.txt");
    village<<"VILLAGE_1 3\nR 1 10.5 705 20.5 0 0 0 0 0 0 0 0 0 600 20 0\n"
           <<"R 2 13.5 705 20.5 0 0 0 0 0 0 0 0 0 600 20 0\n";
    ck(bool(village),"seed villagers");
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    if(kind=="helmet"){
        Item_Stack head{B::Iron_Helmet,1},chest{B::Iron_Chestplate,1};
        ck(inv.equip_armor_from(head)&&inv.equip_armor_from(chest),"equip helmet and chest");
    }
    std::ofstream out(p/"inventory.txt");out<<inv.serialize();ck(bool(out),"inventory");
    std::cout<<"PASS seeded protected platform, player, impact pig, control pig and three anvils.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
