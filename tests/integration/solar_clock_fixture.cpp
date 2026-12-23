// Link with the game objects in place of main.cpp and run from the source directory.
#include "core/game/Hud_Item_Slot.h"
#include "entities/player/Inventory.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "utils/text/Localization.h"
#include "world/blocks/Container_Session.h"
#include "world/chunks/Chunk.h"
#include "world/navigation/Solar_Clock.h"
#include "world/storage/World_File.h"

#include <array>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string_view>

using B=Block_Types;
int main(int argc,char** argv) {
    assert(argc==3 && Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const auto& props=get_block_props(B::Solar_Clock);
    assert(props.is_item && props.name=="Brass Sky Dial");
    const auto* atlas=Atlas_Registry::get_instance().get_atlas("blocks_main");
    assert(atlas && props.uv_icon==atlas->get_uv_coords(Solar_Clock::atlas_frames[Solar_Clock::neutral]));
    std::array<glm::vec4,9> frames;
    for (size_t i=0;i<frames.size();++i) {
        const auto* sprite=Solar_Clock::atlas_frames[i];
        assert(atlas->has_sprite(sprite));
        frames[i]=atlas->get_uv_coords(sprite);
        assert(frames[i].x<frames[i].z && frames[i].y<frames[i].w);
        for (size_t j=0;j<i;++j) assert(frames[i]!=frames[j]);
    }
    for (auto lang:{"en","ru"}) {
        assert(Localization::get().set_language(lang));
        const auto slot=make_hud_slot({B::Solar_Clock,1});
        assert(slot.solar_clock && !slot.empty && !slot.as_cube);
        assert(slot.name==(std::string_view(lang)=="en"?"Brass Sky Dial":"Латунный небесный циферблат"));
    }
    auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);
    for (int i:{1,3,5}) table.slots[i]={B::Gold_Ingot,1};
    table.slots[4]={B::Copper_Wire,1};
    Container_Session craft; craft.open(table);
    assert(craft.peek_crafting_output().is_empty());
    const auto glass=Block_Registry::get_instance().get_block_id("Glass");
    assert(glass!=0);
    table.slots[7]={static_cast<B>(glass),1};
    assert(craft.peek_crafting_output().type==B::Solar_Clock && craft.peek_crafting_output().count==1);
    Inventory inv; inv.set_mode(Game_Mode::Survival);
    craft.quick_move(craft.get_output_slot_index(),inv);
    assert(inv.has_resource(B::Solar_Clock,1) && !inv.has_resource(B::Solar_Clock,2));
    for (const auto& stack:table.slots) assert(stack.is_empty());
    Inventory reopen; reopen.deserialize(inv.serialize());
    assert(reopen.has_resource(B::Solar_Clock,1));

    // Seed a regular save with one clock in each visible inventory location.
    const auto path=std::filesystem::path(argv[1]);
    std::filesystem::create_directories(path);
    World_Settings settings;
    settings.name="AutoTest"; settings.seed=31337; settings.generation_algorithm=6;
    settings.dimension=argv[2]; settings.game_mode="survival"; settings.has_player_position=true;
    settings.player_x=8.5f; settings.player_y=66.f; settings.player_z=8.5f;
    World_File world(path/"world.json");
    if (settings.dimension!="superflat") settings.game_mode="creative";
    assert(world.save(settings));
    if (settings.dimension=="superflat") {
        Chunk_Block_Grid room;
        for (int x=0; x<32; ++x)
            for (int z=0; z<32; ++z)
                for (int y=0; y<16; ++y)
                    if (!(x>=5 && x<=12 && z>=5 && z<=12 && y>=2 && y<=6))
                        room.set(x,y,z,B::Stone);
        assert(world.save_chunk(0,2,0,"superflat_Classic",room));
        assert(world.flush_chunks("superflat_Classic"));
    }
    std::ofstream bag(path/"inventory.txt");
    bag<<"sel 0\nh 0 1180 1\nui_return 6 1180 1 0 0 0 0 0 0 0 0 \"\"\n";
    bag.close(); assert(bag);
    std::cout<<"PASS real workbench, gold/wire/glass consumption, translations, all UVs and inventory round-trip\n";
}
