// Link with the game objects in place of main.cpp; run from the source root.
#include "core/game/Hud_Item_Slot.h"
#include "entities/player/Inventory.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "utils/text/Localization.h"
#include "world/blocks/Container_Session.h"
#include "world/storage/World_File.h"
#include <array>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string_view>

using B=Block_Types;
constexpr B compass=B::Wayfarer_Compass;
int main(int argc,char** argv){
    assert((argc==1||argc==2)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const auto& props=get_block_props(compass);
    assert(props.is_item&&props.name=="Wayfarer Compass");
    const auto* atlas=Atlas_Registry::get_instance().get_atlas("blocks_main");
    assert(atlas&&props.uv_icon==atlas->get_uv_coords("oc_wayfarer_16"));
    std::array<glm::vec4,17> frames;
    for(int i=0;i<17;++i){
        const std::string name=std::string("oc_wayfarer_")+(i<10?"0":"")+std::to_string(i);
        assert(atlas->has_sprite(name));
        frames[i]=atlas->get_uv_coords(name);
        assert(frames[i].x<frames[i].z&&frames[i].y<frames[i].w);
        for(int j=0;j<i;++j)assert(frames[i]!=frames[j]);
    }
    for(auto lang:{"en","ru"}){
        assert(Localization::get().set_language(lang));
        const auto slot=make_hud_slot({compass,1});
        assert(slot.wayfarer_compass&&slot.name==(std::string_view(lang)=="en"?"Wayfarer Compass":"Путевой компас"));
    }
    auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);
    for(int i:{1,3,5,7})table.slots[i]={B::Iron_Ingot,1};
    Container_Session craft;craft.open(table);
    assert(craft.peek_crafting_output().is_empty());
    table.slots[4]={B::Copper_Ingot,1};
    assert(craft.peek_crafting_output().type!=compass);
    table.slots[4]={B::Copper_Wire,1};
    assert(craft.peek_crafting_output().type==compass&&craft.peek_crafting_output().count==1);
    Inventory inventory;inventory.set_mode(Game_Mode::Survival);
    craft.quick_move(craft.get_output_slot_index(),inventory);
    assert(inventory.has_resource(compass,1)&&!inventory.has_resource(compass,2));
    for(auto& slot:table.slots)assert(slot.is_empty());
    Inventory reopened;reopened.deserialize(inventory.serialize());
    assert(reopened.has_resource(compass,1));
    if(argc==2){
        const auto p=std::filesystem::path(argv[1]);
        std::filesystem::create_directories(p);
        World_Settings st;st.name="AutoTest";st.seed=31337;st.generation_algorithm=6;
        st.dimension="superflat";st.game_mode="survival";st.has_player_position=true;
        st.player_x=8.f;st.player_y=8.f;st.player_z=20.f;
        assert(World_File(p/"world.json").save(st));
        std::ofstream bag(p/"inventory.txt");bag<<"sel 0\nh 0 1179 1\n";bag.close();assert(bag);
    }
    std::cout<<"PASS compass uses 4 iron + 1 copper wire, save/reload, 17 UVs and both locale names.\n";
}
