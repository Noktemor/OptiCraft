#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "world/transport/Rail_Carts.h"
#include "world/transport/Rail_Cart_Mesh.h"
#include "world/crafting/Recipe.h"
#include "core/game/Hud_Item_Slot.h"
#include "utils/text/Localization.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    const auto item=Rail_Carts::blast_item;
    ck(get_block_props(item).is_item&&get_block_props(item).name=="Dynamite Cart","registry");
    ck(Localization::get().set_language("ru")&&make_hud_slot({item,1}).name=="Вагонетка с динамитом","localized item");
    std::array<Item_Stack,9> grid{};grid[1]={B::Rail_Cart,1};grid[7]={B::Dynamite,1};
    auto recipe=Recipe_Registry::get_instance().match(grid);ck(recipe&&recipe->output_type==item&&recipe->output_count==1,"actual shapeless recipe");
    Rail_Cart_Visual visual;visual.position=visual.previous={8.5f,7.08f,8.5f};
    std::vector<Chunk_Vertex> base,filled,flash;
    Rail_Cart_Mesh::append(base,visual,1);visual.blast=true;Rail_Cart_Mesh::append(filled,visual,1);
    visual.blast_flash=true;Rail_Cart_Mesh::append(flash,visual,1);
    ck(filled.size()==base.size()+72&&flash.size()==filled.size(),"two original cargo boxes, common vertex path");
    World_Settings s;s.name="Cart gallery";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=8.5f;s.player_y=7.f;s.player_z=13.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    auto key=g.get_storage_key();Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    for(int x:{8,20,27}){c.set(x,7,8,x==8?B::Activator_Rail:B::Mine_Rail);c.set_meta(x,7,8,0);}
    ck(file.save_chunk(0,0,0,key,c)&&file.flush_chunks(key),"section");
    Rail_Carts carts;ck(carts.spawn({8,7,8},0,false,false,false,true),"initial activator cart");
    ck(carts.spawn({20,7,8},0,false,false,false,true),"initial manual cart");
    std::ofstream output(root/"rail_carts_superflat.txt");carts.write(output);ck(bool(output),"serialize carts");
    std::cout<<"PASS actual catalog, localized recipe, cargo mesh, two saved carts.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
