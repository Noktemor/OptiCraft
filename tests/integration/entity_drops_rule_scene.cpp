#include "entities/items/Entity_Recovery.h"
#include "world/decoration/Item_Frames.h"
#include "world/decoration/Armor_Stands.h"
#include "world/transport/Row_Boats.h"
#include "world/transport/Rail_Carts.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "entities/player/Inventory.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <array>
using B=Block_Types;namespace G=World_Game_Rules;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Item_Stack displayed(){Item_Stack a{B::Diamond,1};a.custom_name="Displayed owner";return a;}
static Item_Stack armor(){Item_Stack a{B::Leather_Helmet,1,19};a.custom_name="Owned stand helmet";a.enchant_protection=1;a.leather_color=0x0155aacc;return a;}
static Item_Stack cargo(){Item_Stack a{B::Iron_Ingot,3};a.custom_name="Owned cart cargo";return a;}
static void exact(const Item_Stack& a){
    if(a.custom_name=="Displayed owner")ck(a.type==B::Diamond&&a.count==1,"display item metadata");
    if(a.custom_name=="Owned stand helmet")ck(a.type==B::Leather_Helmet&&a.count==1&&a.damage==19&&a.enchant_protection==1&&a.leather_color==0x0155aacc,"helmet exact");
    if(a.custom_name=="Owned cart cargo")ck(a.type==B::Iron_Ingot&&a.count==3,"cargo exact");
}
static const std::array<B,8> shells{B::Item_Frame,B::Wall_Art,B::Armor_Display,B::Row_Boat,B::Rail_Cart,Rail_Carts::freight_item,Rail_Carts::hopper_item,Rail_Carts::engine_item};
static void native(){
    for(bool enabled:{false,true})for(auto body:shells){
        Dropped_Item_Manager d;std::function<void()> p;std::array<Item_Stack,4> owner{displayed(),armor(),{},cargo()};
        ck(Entity_Recovery::prepare(d,{0,1,0},body,owner,enabled,p)&&p&&d.size()==0,"staging");
        p();p();unsigned owned=0,bodies=0;
        for(const auto& x:d.get_items()){exact(x.stack);if(x.stack.type==body)++bodies;else if(!x.stack.custom_name.empty())++owned;}
        ck(owned==3&&bodies==unsigned(enabled),"shell only suppressed");
        Dropped_Item_Manager blank;ck(Entity_Recovery::prepare(blank,{0,1,0},body,{},enabled,p)&&p,"empty removal");p();
        ck(blank.size()==unsigned(enabled),"empty shell rule");
    }
    std::cout<<"PASS 32 entity recovery preparations, exact contents, idempotent returns.\n";
}
int main(int argc,char**argv)try{
    ck(argc>=2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1];if(mode=="native"){native();return 0;}
    ck(argc==4,"mode path policy");const auto root=std::filesystem::path(argv[2]);const bool enabled=std::string(argv[3])=="enabled";
    World_Settings s;World_File f(root/"world.json");
    if(mode=="verify"||mode=="verify-toggle"){
        ck(f.load(s)&&s.game_rules.enabled(G::Rule::Entity_Drops)==(mode=="verify"?enabled:!enabled),"saved flag");
        Item_Frames frames;Armor_Stands stands;Row_Boats boats;Rail_Carts carts;
        ck(frames.open(root/"item_frames_superflat.txt")&&frames.frames().empty(),"frames and painting removed");
        ck(stands.open(root/"armor_stands_superflat.txt")&&stands.stands().empty(),"stand removed");
        ck(boats.open(root/"row_boats_superflat.txt")&&boats.boats().empty(),"boat removed");
        ck(carts.open(root/"rail_carts_superflat.txt")&&carts.carts().empty(),"cart removed");
        Inventory inv;inv.set_mode(Game_Mode::Survival);std::ifstream bag(root/"inventory.txt");ck(bool(bag),"inventory");
        std::string bytes{std::istreambuf_iterator<char>(bag),{}};inv.deserialize(bytes);
        std::array<unsigned,5> counts{};unsigned display=0,helmet=0,pack=0;
        auto add=[&](const Item_Stack& a){exact(a);
            if(a.custom_name=="Displayed owner")++display;
            if(a.custom_name=="Owned stand helmet")++helmet;
            if(a.custom_name=="Owned cart cargo")pack+=a.count;
            for(unsigned i=0;i<5;++i){auto body=i==4?Rail_Carts::freight_item:shells[i];if(a.type==body)counts[i]+=a.count;}};
        for(size_t i=0;i<inv.get_panel_slot_count();++i)add(inv.get_panel_slot(i));
        std::ifstream loot(root/"dropped_items_superflat.txt");if(loot){Dropped_Item_Manager d;ck(d.load(loot),"physical loot");for(auto& x:d.get_items())add(x.stack);}
        for(unsigned n:counts)ck(n==unsigned(enabled),"each shell once iff enabled");
        ck(display==1&&helmet==1&&pack==3,"exact displayed item, stand armor, cart contents");
        std::cout<<"PASS five entities removed, shells "<<enabled<<", returned display "<<display<<", helmet "<<helmet<<", cargo "<<pack<<'\n';return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh seed");
    s.name="Entity loot";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";
    s.has_player_position=true;s.player_x=12.5f;s.player_y=7.f;s.player_z=11.5f;s.game_rules.set(G::Rule::Entity_Drops,enabled);s.game_rules.set(G::Rule::Mob_Spawning,false);
    ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,6,z,B::Stone);
    c.set(4,8,8,B::Stone);c.set(8,8,8,B::Stone);c.set(24,7,8,B::Mine_Rail);c.set_meta(24,7,8,0);
    ck(f.save_chunk(0,0,0,key,c)&&f.flush_chunks(key),"section");
    Item_Frames frames;ck(frames.open(root/"item_frames_superflat.txt")&&frames.place({4,8,8},2)&&frames.display(0,displayed())&&frames.place({8,8,8},2,1),"frames seeded");
    std::ofstream ff(root/"item_frames_superflat.txt");frames.write(ff);ck(bool(ff),"frames saved");
    Armor_Stands stands;ck(stands.open(root/"armor_stands_superflat.txt")&&stands.place({12,7,8},0)&&stands.equip(0,0,armor()),"stand seed");
    std::ofstream af(root/"armor_stands_superflat.txt");stands.write(af);ck(bool(af),"stand saved");
    Row_Boats boats;auto read=[](glm::ivec3 p)->std::optional<Row_Boats::Cell>{return Row_Boats::Cell{p.y==6?B::Stone:B::Air,0,p.y==6,true};};
    ck(boats.open(root/"row_boats_superflat.txt")&&boats.spawn({18,6,8},{0,0,-1},read),"boat seed");
    std::ofstream bf(root/"row_boats_superflat.txt");boats.write(bf);ck(bool(bf),"boat saved");
    Rail_Carts carts;ck(carts.open(root/"rail_carts_superflat.txt")&&carts.spawn({24,7,8},0,true),"cart seed");
    ck(carts.carts()[0].cargo!=nullptr,"cargo owner");carts.carts()[0].cargo->slots[0]=cargo();
    std::ofstream cf(root/"rail_carts_superflat.txt");carts.write(cf);ck(bool(cf),"cart saved");
    Inventory inv;inv.set_mode(Game_Mode::Survival);std::ofstream bag(root/"inventory.txt");bag<<inv.serialize();ck(bool(bag),"inventory");
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
