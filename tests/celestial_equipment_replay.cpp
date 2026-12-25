#include "utils/configs/Config_Player.h"
#include "entities/player/Player.h"
#include "entities/player/Inventory.h"
#include "entities/items/Dropped_Item.h"
#include "entities/effects/Environment_Damage.h"
#include "hud/layouts/Panel_Layouts.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/Inventory_Codec.h"

#include <cassert>
#include <cmath>
#include <iostream>
#include <thread>

using B=Block_Types;
using Codec=World_Transaction::Inventory_Codec;
using Effect=Status_Effect;

static void check_slots() {
    assert(Inventory::is_amulet(B::Sun_Halo) && Inventory::is_amulet(B::Moon_Amulet));
    assert(!Inventory::is_amulet(B::Moon_Mantle));
    assert(max_stack_for(B::Sun_Halo)==1 && max_stack_for(B::Moon_Amulet)==1);
    assert(Block_Registry::get_instance().is_known(static_cast<Block_ID>(B::Sun_Halo)));
    assert(get_block_props(B::Moon_Mantle).armor_slot==Armor_Slot::Chest);
    assert(get_block_props(B::Moon_Mantle).armor_points>get_block_props(B::Diamond_Chestplate).armor_points);

    Inventory inventory;
    inventory.set_mode(Game_Mode::Survival);
    const auto empty=Codec::capture(inventory);
    assert(empty&&empty->starts_with("OCINV1"));
    Item_Stack halo{B::Sun_Halo,1};
    halo.custom_name="Sunny";
    inventory.set_carried_stack(halo);
    inventory.click_amulet_slot(0);
    assert(!inventory.has_carried_stack()&&inventory.has_amulet(B::Sun_Halo));
    inventory.set_carried_stack(halo);
    inventory.click_amulet_slot(1);
    assert(inventory.get_amulet_slot(1).is_empty()&&inventory.get_carried_stack().type==B::Sun_Halo);
    inventory.set_carried_stack({B::Moon_Mantle,1});
    inventory.click_amulet_slot(1);
    assert(inventory.get_amulet_slot(1).is_empty()&&inventory.get_carried_stack().type==B::Moon_Mantle);
    inventory.click_armor_slot(1);
    assert(!inventory.has_carried_stack()&&inventory.get_armor_slot(1).type==B::Moon_Mantle);
    inventory.set_carried_stack({B::Moon_Amulet,1});
    inventory.click_amulet_slot(1);
    assert(!inventory.has_carried_stack()&&inventory.has_amulet(B::Moon_Amulet));
    inventory.set_carried_stack({B::Torch,1});
    inventory.click_offhand(false);
    assert(!inventory.has_carried_stack()&&inventory.offhand().type==B::Torch);

    const auto assert_equipped=[](const Inventory& loaded) {
        assert(loaded.get_armor_slot(1).type==B::Moon_Mantle);
        assert(loaded.get_amulet_slot(0).type==B::Sun_Halo&&loaded.get_amulet_slot(0).custom_name=="Sunny");
        assert(loaded.get_amulet_slot(1).type==B::Moon_Amulet);
        assert(loaded.offhand().type==B::Torch);
    };
    Inventory from_text;
    from_text.deserialize(inventory.serialize());
    assert_equipped(from_text);
    const auto binary=Codec::capture(inventory);
    assert(binary&&binary->starts_with("OCINV3"));
    Inventory from_binary;
    assert(Codec::restore(from_binary,*binary));
    assert_equipped(from_binary);
    auto corrupt=Codec::decode(*binary);
    assert(corrupt);
    corrupt->items[Codec::offhand_slots+1]=halo;
    assert(!Codec::encode(*corrupt));
    from_binary.click_amulet_slot(0);
    assert(!from_binary.has_amulet(B::Sun_Halo)&&from_binary.get_carried_stack().type==B::Sun_Halo);
    assert(Codec::restore(from_binary,*empty)&&!from_binary.has_amulet(B::Moon_Amulet));
    assert(from_binary.offhand().is_empty());
    from_binary.set_carried_stack({B::Torch,1});
    from_binary.click_offhand(false);
    const auto legacy_offhand=Codec::capture(from_binary);
    assert(legacy_offhand&&legacy_offhand->starts_with("OCINV2"));

    for (const auto& panel : {Panel_Layouts::inventory_survival(27),Panel_Layouts::inventory_creative(1,0,27,6,"")}) {
        using namespace Panel_Layouts::Panel_Slot_Ids;
        int found=0;
        for (const auto& slot:panel.slots) {
            if(slot.id<k_inventory_amulet_base||slot.id>=k_inventory_amulet_base+k_inventory_amulet_count) continue;
            ++found;
            assert(slot.pos.x>=0.f&&slot.pos.x+16.f<=panel.size.x);
            assert(slot.pos.y>=0.f&&slot.pos.y+16.f<=panel.size.y);
            for (const auto& other:panel.slots) if(other.id!=slot.id)
                assert(std::abs(other.pos.x-slot.pos.x)>=16.f||std::abs(other.pos.y-slot.pos.y)>=16.f);
        }
        assert(found==2);
    }
}

static void check_effects() {
    Player human;
    human.set_celestial_equipment(true,true,true);
    assert(human.wears_sun_halo()&&human.wears_moon_mantle());
    assert(human.effects().has(Effect::Fire_Resistance));
    human.effects().apply(Effect::Fire_Resistance,3.f,1);
    human.set_celestial_equipment(false,false,false);
    assert(human.effects().amplifier(Effect::Fire_Resistance)==1);
    human.set_celestial_equipment(true,false,false);
    human.effects().update(4.f);
    assert(human.effects().amplifier(Effect::Fire_Resistance)==0);
    human.set_celestial_equipment(false,false,false);
    assert(!human.effects().has(Effect::Fire_Resistance));
    // Проверяем одно пересечение порога истощения без упора обоих результатов в ноль.
    const auto saturation=[](bool halo) {
        Player p;
        p.set_hunger_enabled(true);
        p.set_celestial_equipment(halo,false,false);
        p.add_exhaustion(Config::hunger_exhaustion_threshold*.9f);
        p.update_hunger(.05f);
        return p.get_saturation();
    };
    assert(saturation(true)<saturation(false));

    Dropped_Item_Manager drops;
    const glm::vec3 center{8.5f,6.f,8.5f};
    drops.spawn_from_mob(center,{B::Sun_Halo,1});
    drops.spawn_from_mob(center,{B::Diamond,1});
    std::function<void()> commit;
    assert(drops.prepare_blast_drops({},center,5.f,commit));
    commit();
    assert(drops.get_items().size()==1&&drops.get_items().front().stack.type==B::Sun_Halo);
}

static void check_physics() {
    Chunk_Manager chunks(2,false);
    chunks.set_vertical_radius(1);
    chunks.set_world_generator(std::make_shared<World_Generator>("Classic",123,Dimension_Id::Superflat));
    bool ready=false;
    for (int i=0;i<300;++i) {
        chunks.update_player_position(8,6,8);
        chunks.collect_finished_chunks();
        if (Environment_Damage::resident_block(chunks,8,5,22)
            &&Environment_Damage::resident_block(chunks,8,6,8)) { ready=true;break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(ready);
    for (int y=6;y<=8;++y) assert(chunks.set_block_world(1,y,1,B::Lava));
    assert(chunks.set_block_world(3,6,3,B::Fire));
    constexpr glm::vec3 player_far{50.f,50.f,50.f};
    Dropped_Item_Manager liquid;
    liquid.spawn({B::Sun_Halo,1},{1.5f,6.1f,1.5f},{0.f,0.f,0.f});
    liquid.spawn({B::Sun_Halo,1},{3.5f,6.1f,3.5f},{0.f,0.f,0.f});
    for (int tick=0;tick<36;++tick) liquid.update(.05f,chunks,player_far,1.8f,nullptr);
    assert(liquid.get_items().size()==2&&liquid.get_items().front().position.y>8.7f);

    const auto trial=[&](bool halo,bool mantle,bool moon,bool speed,bool crown,bool jumping) {
        Player player;
        player.set_position({8.5f,6.01f,8.5f});
        player.set_celestial_equipment(halo,mantle,moon);
        player.set_thorn_crown(crown,false);
        if(speed)player.effects().apply(Effect::Speed,10.f,0);
        for(int i=0;i<4;++i) player.update(.05f,chunks);
        Input_Manager::Move_Input input{};
        input.forward=jumping?0.f:1.f;
        input.sprint=!jumping;
        input.jump=jumping;
        float max_y=player.get_position().y, max_speed=0.f;
        for(int i=0;i<20;++i) {
            player.set_movement_input(input,{0.f,0.f,1.f},{1.f,0.f,0.f});
            player.update(.05f,chunks);
            max_y=std::max(max_y,player.get_position().y);
            max_speed=std::max(max_speed,player.get_horizontal_speed());
            input.jump=false;
        }
        return jumping?max_y-6.f:max_speed;
    };
    const auto plain=trial(false,false,false,false,false,false);
    const auto quieter=trial(false,true,false,false,false,false);
    assert(plain>4.f&&std::abs(quieter/plain-.96f)<.01f);
    const auto crown_speed=trial(false,false,false,true,true,false);
    const auto stacked=trial(true,false,false,true,true,false);
    assert(stacked>crown_speed);
    const auto jump=trial(false,false,false,false,false,true);
    const auto moon_jump=trial(false,false,true,false,false,true);
    assert(jump>.5f&&moon_jump>jump*1.35f);
    std::cout<<"Moves: "<<plain<<" -> mantle "<<quieter<<"; crown + potion "<<crown_speed<<" -> with halo "<<stacked
             <<"; jump "<<jump<<" -> moon amulet "<<moon_jump<<"\n";
}

int main() {
    check_slots();
    check_effects();
    check_physics();
    std::cout<<"Celestial equipment replay passed\n";
}
