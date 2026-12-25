#include "world/crafting/Leaf_Loot.h"
#include "world/crafting/Leaf_Decay.h"
#include "world/enchanting/Silk_Mining.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;namespace L=Leaf_Loot;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
static constexpr std::array<B,16> leaves{B::Oak_Leaf,B::Birch_Leaves,B::Spruce_Leaves,B::Jungle_Leaves,B::Acacia_Leaves,B::Slimewood_Leaves,B::Beech_Leaves,B::Redwood_Leaves,B::Mangrove_Leaves,B::Willow_Leaves,B::Skywood_Leaves,B::Glowwood_Leaves,B::Baobab_Leaves,B::Palm_Leaves,B::Cherry_Leaves,B::Aspen_Leaves};
static void native(){
    Item_Stack axe{B(93),1};axe.enchant_silk_touch=1;
    Item_Stack pick{B(92),1};pick.enchant_silk_touch=1;
    ck(L::sapling_denominator(B::Oak_Leaf,0)==20&&L::sapling_denominator(B::Oak_Leaf,1)==16&&L::sapling_denominator(B::Oak_Leaf,2)==12&&L::sapling_denominator(B::Oak_Leaf,3)==10,"ordinary fortune denominators");
    ck(L::sapling_denominator(B::Jungle_Leaves,0)==40&&L::sapling_denominator(B::Jungle_Leaves,3)==24,"jungle fortune denominators");
    ck(L::apple_denominator(0)==200&&L::apple_denominator(3)==120,"apple fortune denominators");
    Dropped_Item_Manager d;size_t rolls=0;
    for(B leaf:leaves){
        ck(Plant_Harvest::leaves(leaf)&&L::sapling(leaf)!=B::Air,"complete species map");
        ck(Silk_Mining::captures(leaf,0,axe,true)&&Silk_Mining::captures(leaf,Leaf_Decay::persistent_bit,axe,true),"silk leaf both provenances");
        ck(!Silk_Mining::captures(leaf,1,axe,true)&&!Silk_Mining::captures(leaf,0,pick,true),"reject unrelated metadata/tool");
        for(int f=0;f<=3;++f){
            std::vector<B> guaranteed;
            L::ordinary(leaf,f,[](unsigned){return 0u;},[&](B b){guaranteed.push_back(b);});
            ck(guaranteed.size()==(leaf==B::Oak_Leaf?3u:2u)&&guaranteed.front()==L::sapling(leaf),"guaranteed item identity");
            L::ordinary(leaf,f,[](unsigned n){return n-1;},[&](B){ck(false,"no drop at failed roll");});
            for(unsigned i=0;i<1024;++i){
                std::function<void()> publish;
                ck(d.prepare_player_drops({0,0,0},leaf,i%2,f,{},publish),"actual prepare");
                ck(d.get_items().empty(),"no early publication");publish();++rolls;
                for(const auto& item:d.get_items())ck(item.stack.count==1&&item.experience==0&&
                    (item.stack.type==L::sapling(leaf)||item.stack.type==B::Stick||(leaf==B::Oak_Leaf&&item.stack.type==B::Apple)),"only natural items");
                d.clear();
            }
        }
        std::function<void()> publish;
        ck(d.prepare_player_drops({0,0,0},leaf,true,0,{},publish,true),"silk prepare");publish();
        ck(d.get_items().size()==1&&d.get_items()[0].stack.type==leaf&&d.get_items()[0].stack.count==1,"exact silk leaf only");
        d.clear();
        for(int i=0;i<64;++i){
            const auto check=[&]{
                for(const auto& item:d.get_items())ck(!Plant_Harvest::leaves(item.stack.type)&&item.experience==0,"no full leaf from mechanical destruction");
                d.clear();
            };
            std::function<void()> p,b;
            ck(d.prepare_piston_drops({{glm::ivec3(0),leaf}},p),"piston prepare");p();check();
            ck(d.prepare_blast_drops({{glm::ivec3(0),leaf,{}}},glm::vec3(0),1.f,b),"blast prepare");b();check();
        }
    }
    std::cout<<"PASS "<<rolls<<" actual natural loot rolls, 16 exact silk leaves and fortune controls; 2048 mechanical loot rolls\n";
}
int main(int argc,char**argv)try{
    ck(argc>=2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    if(std::string_view(argv[1])=="native"){native();return 0;}
    ck(argc==3,"mode/path");const std::string_view mode=argv[1];const auto root=std::filesystem::absolute(argv[2]);
    World_Generator g("Classic",31337,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    World_File f(root/"world.json");
    if(mode=="verify"){
        Chunk_Block_Grid b;ck(f.load_chunk(0,0,0,key,b),"saved section");for(int x:{8,16,24})ck(b.get(x,6,10)==B::Air,"all three mined");
        std::ifstream in(root/"inventory.txt");Inventory inv;inv.set_mode(Game_Mode::Survival);inv.deserialize(std::string((std::istreambuf_iterator<char>(in)),{}));
        unsigned oak=0,birch=0,palm=0;
        const auto add=[&](const Item_Stack& item){if(item.type==B::Oak_Leaf)oak+=item.count;else if(item.type==B::Birch_Leaves)birch+=item.count;else if(item.type==B::Palm_Leaves)palm+=item.count;};
        for(size_t i=0;i<inv.get_panel_slot_count();++i)add(inv.get_panel_slot(i));
        std::ifstream from(root/"dropped_items_superflat.txt");Dropped_Item_Manager d;if(from){ck(d.load(from),"saved physical drops");for(auto& item:d.get_items())add(item.stack);}
        ck(oak==0&&birch==1&&palm==1,"bare hands no full leaf, silk and shears exactly one each");
        ck(inv.get_hotbar_slot(0).damage==1&&inv.get_hotbar_slot(1).damage==1,"tool wear exactly once");
        std::cout<<"PASS durable exact leaf items from silk and shears, no bare-hand leaves\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh state");
    World_Settings s;s.name="Leaf harvest";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=8.5f;s.player_y=7.f;s.player_z=10.5f;s.day_time=.75f;
    ck(f.save(s),"settings");Chunk_Block_Grid b;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);
    b.set(8,6,10,B::Oak_Leaf);b.set(16,6,10,B::Birch_Leaves);b.set_meta(16,6,10,Leaf_Decay::persistent_bit);b.set(24,6,10,B::Palm_Leaves);
    ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"floor");
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    auto& selected=*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);selected={B(93),1};selected.enchant_silk_touch=1;
    *inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start+1)={B::Shears,1};
    std::ofstream out(root/"inventory.txt");out<<inv.serialize();ck(bool(out),"inventory");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
