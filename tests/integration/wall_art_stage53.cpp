#include "core/game/Hud_Item_Slot.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "utils/text/Localization.h"
#include "world/blocks/Container_Session.h"
#include "world/decoration/Item_Frame_Mesh.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/crafting/Recipe.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <array>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string_view>
#include <thread>

using B=Block_Types;
constexpr B art=B::Wall_Art;
int main(int argc,char** argv){
    assert((argc==1||argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const auto& props=get_block_props(art);
    assert(props.is_item&&props.name=="Wall Art");
    assert(props.uv_side!=props.uv_top&&props.uv_side!=props.uv_bottom&&props.uv_top!=props.uv_bottom);
    for(auto lang:{"en","ru"}){
        assert(Localization::get().set_language(lang));
        assert(make_hud_slot({art,1}).name==(std::string_view(lang)=="ru"?"Настенная картина":"Wall Art"));
    }
    const auto& catalog=Recipe_Registry::get_instance();
    int checked=0;
    for(size_t i=0;!catalog.tag_name(i).empty();++i){
        if(catalog.tag_name(i)!="wool")continue;
        for(auto wool:catalog.tag_members(i)){
            auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);
            for(int k=0;k<9;++k)table.slots[k]={k==4?wool:B::Stick,1};
            Container_Session craft;craft.open(table);
            assert(craft.peek_crafting_output().type==art);
            Inventory inv;inv.set_mode(Game_Mode::Survival);
            craft.quick_move(craft.get_output_slot_index(),inv);
            assert(inv.has_resource(art,1)&&!inv.has_resource(art,2));
            for(int k=0;k<9;++k)assert(table.slots[k].is_empty());
            ++checked;
        }
    }
    assert(checked==16);
    for(uint8_t motif=1;motif<=3;++motif){
        std::vector<Chunk_Vertex> q;
        Item_Frame_Mesh::append(q,{{0,0,0},{0,0,1},B::Air,0,14.f,motif});
        const auto uv=motif==1?props.uv_side:motif==2?props.uv_top:props.uv_bottom;
        assert(q.size()==6);
        // All vertices belong to the hanging quad and expected atlas rectangle.
        for(auto vertex:q){
            const auto [x,y,z,u,v,nx,ny,nz,light]=vertex;
            assert(std::abs(x)==.46f&&std::abs(y)==.46f&&z==0&&
                   (u==uv.x||u==uv.z)&&(v==uv.y||v==uv.w)&&nz==1&&light==14.f);
        }
    }
    if(argc==3){
        const std::filesystem::path saved(argv[2]);
        Item_Frames mounts;assert(mounts.open(saved/"item_frames_superflat.txt"));
        assert(mounts.frames().size()==2&&!mounts.comparator_signal({10,8,11},{0,0,1}));
        assert(mounts.comparator_signal({13,8,11},{0,0,1})==0);
        std::ifstream drops(saved/"dropped_items_superflat.txt");
        Dropped_Item_Manager loot;assert(drops&&loot.load(drops));
        int total=0;for(auto& d:loot.get_items())if(d.stack.type==art)total+=d.stack.count;
        assert(total==1);
    }
    if(argc==2){
        const auto path=std::filesystem::path(argv[1]);
        std::filesystem::create_directories(path);
        const World_File file(path/"world.json");
        World_Settings st;st.name="AutoTest";st.seed=31337;st.generation_algorithm=6;
        st.dimension="superflat";st.game_mode="survival";st.has_player_position=true;
        st.player_x=10.5f;st.player_y=8.f;st.player_z=13.5f;assert(file.save(st));
        auto gen=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);
        gen->set_generation_algorithm(6);
        Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);
        const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(25);
        while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<end){
            w.update_player_position(10.5f,8.f,13.5f);
            std::this_thread::sleep_for(std::chrono::milliseconds(6));
        }
        assert(w.is_chunk_loaded(0,0,0));
        for(int x=7;x<=14;++x)for(int z=9;z<=15;++z){
            if(w.get_block_world(x,7,z)!=B::Stone)assert(w.set_block_world(x,7,z,B::Stone));
        }
        for(int x:{9,10,11,13}){
            assert(w.set_block_world(x,8,11,B::Stone));
            assert(w.set_block_world(x,9,11,B::Stone));
        }
        assert(w.save_all());
        std::ofstream inventory(path/"inventory.txt");inventory<<"sel 0\nh 0 1176 2\n";inventory.close();assert(inventory);
        // Retained old empty frame and a second painting to test loss of support.
        Item_Frames mounts;assert(mounts.place({11,8,11},2,3)&&mounts.place({13,8,11},2));
        std::ofstream out(path/"item_frames_superflat.txt");mounts.write(out);out.close();assert(out);
    }
    std::cout<<"PASS paints from all 16 wool colours; atlas faces, meshes and translations."<<std::endl;
}
