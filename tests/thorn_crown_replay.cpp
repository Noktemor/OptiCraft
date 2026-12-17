#include "entities/player/Player.h"
#include "entities/player/Inventory.h"
#include "entities/player/Thorn_Crown.h"
#include "entities/items/Dropped_Item.h"
#include "entities/effects/Environment_Damage.h"
#include "mobs/Knight_Ai.h"
#include "mobs/Boss.h"
#include "mobs/Mobs_Update.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"

#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>

static void check_equipment() {
    assert(get_block_props(Thorn_Crown::item).armor_slot==Armor_Slot::Head);
    assert(max_stack_for(Thorn_Crown::item)==1);
    Inventory inventory;
    inventory.set_mode(Game_Mode::Survival);
    Player human;
    human.effects().apply(Status_Effect::Resistance,20.f,3);
    Absorption_Buffer ward;ward.grant(true);
    human.restore_absorption(ward.encode());
    Item_Stack crown{Thorn_Crown::item,1};
    assert(inventory.equip_armor_from(crown)&&crown.is_empty());
    human.set_thorn_crown(inventory.get_armor_slot(0).type==Thorn_Crown::item);
    assert(human.get_health()==16&&human.absorption_health()==16);
    human.set_thorn_crown(true);
    assert(human.get_health()==16);
    Inventory restored;
    restored.deserialize(inventory.serialize());
    assert(restored.get_armor_slot(0).type==Thorn_Crown::item);
    Player from_disk;
    from_disk.set_thorn_crown(true,false);
    assert(from_disk.get_health()==20&&from_disk.wears_thorn_crown());
    restored.click_armor_slot(0);
    human.set_thorn_crown(restored.get_armor_slot(0).type==Thorn_Crown::item);
    assert(human.get_health()==12&&human.absorption_health()==16);
    human.set_thorn_crown(false);
    assert(human.get_health()==12);
    std::cout<<"crown: equipment state, 4+4 direct HP, no duplicate or load charge\n";
}

static void check_timers() {
    Status_Effects bare,crowned;
    for (auto effect:{Status_Effect::Poison,Status_Effect::Slowness,Status_Effect::Regeneration}) {
        bare.apply(effect,8.4f,0);
        crowned.apply(effect,8.4f,0);
    }
    int plain_ticks=0,crown_ticks=0;
    for (int t=0;t<179;++t) {
        bare.update(.05f);
        crowned.update(.05f,Thorn_Crown::negative_timer_rate);
        plain_ticks+=bare.take_poison_ticks();
        crown_ticks+=crowned.take_poison_ticks();
    }
    assert(!bare.has(Status_Effect::Poison)&&!bare.has(Status_Effect::Slowness));
    assert(crowned.has(Status_Effect::Poison)&&crowned.has(Status_Effect::Slowness));
    assert(!crowned.has(Status_Effect::Regeneration)&&!bare.has(Status_Effect::Regeneration));
    for(int t=0;t<78;++t) {
        crowned.update(.05f,Thorn_Crown::negative_timer_rate);
        crown_ticks+=crowned.take_poison_ticks();
    }
    assert(!crowned.has(Status_Effect::Poison)&&!crowned.has(Status_Effect::Slowness));
    assert(plain_ticks==4&&crown_ticks==6);
}

static float sprint(Chunk_Manager& chunks,bool crown) {
    Player player;
    player.set_position({8.5f,6.01f,8.5f});
    player.set_thorn_crown(crown,false);
    for(int i=0;i<4;++i) player.update(.05f,chunks);
    Input_Manager::Move_Input input{};
    input.forward=1.f;
    input.sprint=true;
    float maximum=0.f;
    for(int i=0;i<20;++i) {
        player.set_movement_input(input,{0.f,0.f,1.f},{1.f,0.f,0.f});
        player.update(.05f,chunks);
        maximum=std::max(maximum,player.get_horizontal_speed());
    }
    return maximum;
}

static void check_bosses(Chunk_Manager& chunks) {
    constexpr glm::vec3 start{8.5f,6.f,8.5f};
    const Player_Armor_View first{Thorn_Crown::item,Block_Types::Iron_Chestplate,
        Block_Types::Diamond_Leggings,Block_Types::Gold_Boots};
    auto second=first;
    second[0]=Block_Types::Leather_Helmet;
    Knight_Ai knight("Armor observer",start);
    assert(knight.load_model());
    Knight_Player_View target;
    target.position=start+glm::vec3(0,0,7.f);
    target.armor=first;
    knight.face_towards(target.position);
    knight.update(.05f,target,chunks);
    assert(knight.visible_armor()==first);
    target.armor=second;
    knight.update(.05f,target,chunks);
    assert(knight.visible_armor()==second);
    target.visibility_factor=0.f;
    knight.update(.05f,target,chunks);
    assert(!knight.visible_armor());

    for(auto kind:{Boss_Kind::Moon_Princess,Boss_Kind::Sun_Princess}) {
        Boss boss(kind,"Armor observer",start);
        assert(boss.load_model());
        Boss_Player_View view;
        view.position=start+glm::vec3(0,0,7.f);
        view.armor=first;
        boss.update(.05f,view,&chunks);
        assert(boss.visible_armor()==first);
        view.armor=second;
        boss.update(.05f,view,&chunks);
        assert(boss.visible_armor()==second);
        view.visibility_factor=0.f;
        boss.update(.05f,view,&chunks);
        assert(!boss.visible_armor());
    }

    Mobs_Update mobs;
    Dropped_Item_Manager drops;
    assert(mobs.summon_boss(Boss_Kind::Knight,start,chunks));
    const auto count=[&] {
        int crowns=0;
        for(const auto& piece:drops.get_items())
            if(piece.stack.type==Thorn_Crown::item) crowns+=piece.stack.count;
        return crowns;
    };
    mobs.damage_in_radius(start,20.f,1.f,drops);
    assert(count()==0);
    mobs.damage_in_radius(start,20.f,10000.f,drops);
    mobs.damage_in_radius(start,20.f,10000.f,drops);
    assert(count()==1);
    assert(mobs.summon_boss(Boss_Kind::Knight,start,chunks));
    assert(mobs.kill_all(&drops)==1);
    assert(mobs.kill_all(&drops)==0 && count()==2);
    std::cout<<"bosses: exact live armor, no concealed snapshot; one crown per kill\n";
}

int main() {
    check_equipment();
    check_timers();
    Chunk_Manager chunks(2,false);
    chunks.set_vertical_radius(1);
    chunks.set_world_generator(std::make_shared<World_Generator>("Classic",123,Dimension_Id::Superflat));
    bool ready=false;
    for(int i=0;i<300;++i) {
        chunks.update_player_position(8,6,8);
        chunks.collect_finished_chunks();
        ready=Environment_Damage::resident_block(chunks,8,5,22).has_value()&&
              Environment_Damage::resident_block(chunks,1,13,1).has_value()&&
              Environment_Damage::resident_block(chunks,8,6,8).has_value();
        if(ready)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(ready);
    const float plain=sprint(chunks,false), fast=sprint(chunks,true);
    std::cout<<"crown sprint: "<<plain<<" -> "<<fast<<" blocks/sec\n";
    assert(plain>4.f && fast/plain>1.72f && fast/plain<1.95f);
    check_bosses(chunks);
}
