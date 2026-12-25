#include "world/blocks/Block_Interaction.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/crafting/Leaf_Decay.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Inventory.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "physics/Tnt_Queue.h"
#include "physics/Falling_Blocks.h"
#include <chrono>
#include <thread>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;namespace G=World_Game_Rules;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Item_Stack owned(){Item_Stack s{B::Iron_Ingot,3};s.custom_name="Chest owned";return s;}
static int stored(const Dropped_Item_Manager& d){int n=0;for(const auto& a:d.get_items())if(a.stack.custom_name=="Chest owned"){ck(a.stack.type==B::Iron_Ingot,"escrow type");n+=a.stack.count;}return n;}
static int xp(const Dropped_Item_Manager& d){int n=0;for(const auto& a:d.get_items())n+=a.experience;return n;}
static unsigned count(const Dropped_Item_Manager& d,B b){unsigned n=0;for(const auto& a:d.get_items())if(a.stack.type==b)n+=a.stack.count;return n;}
static void native(const std::filesystem::path& root){
    ck(std::filesystem::create_directory(root),"fresh native root");
    for(bool enabled:{false,true}){
        Dropped_Item_Manager drops;drops.set_tile_drops(enabled);std::function<void()> p;
        ck(drops.prepare_player_drops({1,7,4},B::Diamond_Ore,true,0,{},p)&&p,"ore prepare");ck(drops.size()==0,"publication after edit only");p();p();
        ck(count(drops,B::Diamond)==(enabled?1u:0u)&&xp(drops)==(enabled?5:0),"generated ore+XP");
        drops.clear();ck(drops.tile_drops()==enabled,"clear does not reset world policy");
        ck(drops.prepare_player_drops({1,7,4},B::Diamond_Ore,true,0,{},p,true),"silk");p();
        ck(count(drops,B::Diamond_Ore)==unsigned(enabled)&&xp(drops)==0,"silk policy");
        drops.clear();
        ck(drops.prepare_player_drops({1,7,4},B::Chest,true,0,{owned()},p),"container");p();p();
        ck(count(drops,B::Chest)==unsigned(enabled)&&stored(drops)==3,"owned contents regardless of rule");
        drops.clear();
        ck(drops.prepare_player_drops({1,7,4},B::Furnace,true,0,{},p,false,500),"smelting XP");p();
        ck(count(drops,B::Furnace)==unsigned(enabled)&&xp(drops)==5,"earned stored XP preserved");
        drops.clear();
        ck(drops.prepare_player_drops({1,7,4},B::Wheat_Crop_3,true,0,{},p),"crop");p();
        ck(count(drops,B::Wheat)==unsigned(enabled),"crop rule");
        drops.clear();
        ck(drops.prepare_piston_drops({{{1,7,4},B::Lever}},p),"piston");p();p();
        ck(count(drops,B::Lever)==unsigned(enabled),"piston rule");
        drops.clear();
        ck(drops.prepare_tile_drop({1,7,4},{B::Lever,1},p),"attachment");p();
        ck(count(drops,B::Lever)==unsigned(enabled),"attachment rule");
        drops.clear();
        ck(drops.prepare_mob_drop({1,7,4},owned(),p),"non-tile owner");p();
        ck(stored(drops)==3,"non-tile unaffected");
        drops.clear();
        // Blast damages prior physical stock even if its own tile loot is off.
        drops.spawn({B::Gold_Ingot,2},{1.5f,7.5f,4.5f},{0,0,0});
        ck(drops.prepare_blast_drops({{{1,7,4},B::Chest,{owned()}}},{1.5f,7.5f,4.5f},4.f,p),"blast prepare");p();
        ck(count(drops,B::Gold_Ingot)==0&&count(drops,B::Chest)==unsigned(enabled)&&stored(drops)==3,"blast stock, owner, generated gates");
        std::cout<<"PASS "<<enabled<<" ore, silk, chest, furnace XP, crop, piston, attachment, unrelated items, blast.\n";
    }
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(root/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,6,z,B::Stone);
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"floor");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    for(int i=0;i<1500&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(16,7,12);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    for(bool enabled:{false,true}){
        const int x=enabled?24:8;ck(w.set_block_world(x,8,12,B::Chest),"world chest");
        auto* owner=w.get_block_entity(x,8,12);ck(owner&&owner->type==Block_Entity_Type::Chest,"actual chest owner");owner->slots[0]=owned();
        Block_Interaction blast;Dropped_Item_Manager drops;drops.set_tile_drops(enabled);Tnt_Queue q;Falling_Blocks falling;
        ck(blast.explode({x,8,12},2.f,w,drops,q,falling,10),"actual block explosion");
        ck(w.get_block_world(x,8,12)==B::Air&&!w.get_block_entity(x,8,12),"actual chest destroyed");
        ck(stored(drops)==3&&count(drops,B::Chest)==unsigned(enabled),"actual blast escrow and tile policy");
    }
    std::cout<<"PASS 2 actual world explosions and complete owner/reward staging matrix.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);
    if(mode=="native"){native(root);return 0;}
    World_Settings s;World_File f(root/"world.json");World_Generator g("Classic",31337,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    if(mode=="verify"||mode=="verify-toggle"){
        ck(f.load(s)&&s.game_rules.enabled(G::Rule::Tile_Drops)==(mode=="verify"),"saved rule");
        Chunk_Block_Grid b;ck(f.load_chunk(0,0,0,key,b),"saved section");
        for(int x:{4,10,16,22,28})ck(b.get(x,6,10)==B::Air,"all five real blocks mined");
        std::ifstream bag(root/"inventory.txt");ck(bool(bag),"saved inventory");
        std::string bytes{std::istreambuf_iterator<char>(bag),{}};inv.deserialize(bytes);
        unsigned diamond=0,leaves=0,chest=0,owner=0;int totalxp=inv.total_xp();
        auto add=[&](const Item_Stack& a){if(a.type==B::Diamond)diamond+=a.count;
            if(a.type==B::Birch_Leaves)leaves+=a.count;if(a.type==B::Chest)chest+=a.count;
            if(a.custom_name=="Chest owned"){ck(a.type==B::Iron_Ingot,"stored named");owner+=a.count;}};
        for(size_t i=0;i<inv.get_panel_slot_count();++i)add(inv.get_panel_slot(i));
        std::ifstream items(root/"dropped_items_superflat.txt");if(items){Dropped_Item_Manager d;ck(d.load(items),"physical drops");for(auto& a:d.get_items()){add(a.stack);totalxp+=a.experience;}}
        ck(diamond==1&&leaves==1&&chest==0&&owner==3&&totalxp==5,"mining generated items and earned XP exact, escrow returned");
        std::cout<<"PASS saved real mining diamond "<<diamond<<" leaf "<<leaves<<" chest "<<chest<<" owned "<<owner<<" XP "<<totalxp<<'\n';return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh seed");
    s.name="Tile loot";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=4.5f;s.player_y=7.f;s.player_z=10.5f;
    s.game_rules.set(G::Rule::Tile_Drops,false);s.game_rules.set(G::Rule::Mob_Spawning,false);ck(f.save(s),"save");
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);
    b.set(4,6,10,B::Diamond_Ore);b.set(10,6,10,B::Birch_Leaves);b.set_meta(10,6,10,Leaf_Decay::persistent_bit);
    b.set(16,6,10,B::Chest);b.set(22,6,10,B::Diamond_Ore);b.set(28,6,10,B::Birch_Leaves);b.set_meta(28,6,10,Leaf_Decay::persistent_bit);
    ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"seed blocks");
    Block_Entity_Map map;auto chest=Block_Entity::make(Block_Entity_Type::Chest);chest.slots[0]=owned();
    map.emplace(glm::ivec3{16,6,10},std::move(chest));ck(Block_Entity_Store::save(root/("block_entities_"+key+".json"),map),"seed physical owner");
    *inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B(97),1};
    *inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start+1)={B::Shears,1};
    *inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start+2)={B(93),1};
    std::ofstream out(root/"inventory.txt");out<<inv.serialize();ck(bool(out),"inventory");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
