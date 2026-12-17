#include "entities/player/Player_Actions.h"

#include "audio/WorldAudio.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Inventory.h"
#include "entities/player/Player.h"
#include "world/blocks/Block_Interaction.h"
#include "world/blocks/World_Container_Binding.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include <chrono>
#include <thread>

#include <cassert>
#include <cmath>
#include <iostream>

using B = Block_Types;

static void check_container_binding() {
    Chunk_Manager chunks(2, false);
    chunks.set_vertical_radius(2);
    chunks.set_world_generator(std::make_shared<World_Generator>("Classic", 123, Dimension_Id::Superflat));
    const glm::ivec3 a{8, 7, 9}, b{9, 7, 9};
    for (int i = 0; i < 300 && !chunks.is_chunk_loaded(0,0,0); ++i) {
        chunks.update_player_position(8, 7, 8);
        chunks.collect_finished_chunks();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(chunks.set_block_world(a.x,a.y,a.z,B::Chest));
    assert(chunks.set_block_world(b.x,b.y,b.z,B::Chest));
    auto* left = chunks.get_block_entity(a.x,a.y,a.z);
    auto* right = chunks.get_block_entity(b.x,b.y,b.z);
    assert(left && right);
    left->paired_dx = 1;
    right->paired_dx = -1;
    const auto click_a = World_Container_Binding::resolve(chunks, a, *left);
    const auto click_b = World_Container_Binding::resolve(chunks, b, *right);
    assert(click_a.anchor == click_b.anchor && click_a.primary == click_b.primary);
    World_Container_Binding binding;
    binding.bind(click_a);
    assert(binding.active() && binding.touches(a) && binding.touches(b));
    assert(binding.valid_for(chunks, glm::vec3(a), click_a.primary));
    assert(!binding.valid_for(chunks, glm::vec3(40,7,40), click_a.primary));
    assert(chunks.set_block_world(click_a.peer->x,click_a.peer->y,click_a.peer->z,B::Air));
    assert(!binding.valid_for(chunks, glm::vec3(a), click_a.primary));
    binding.clear();
    assert(!binding.active() && !binding.touches(a) && !binding.paired());
    std::cout << "PASS double chest ordering, reach, removal and detachment\n";
}

int main() {
    Player_Actions actions;
    Player player;
    Inventory inventory;
    inventory.set_mode(Game_Mode::Survival);
    Dropped_Item_Manager drops;
    Audio::WorldAudio audio;
    Block_Interaction blocks;
    const Player_Actions::Actor actor{player, inventory, drops, audio};
    const auto slot = [&](const size_t index) -> Item_Stack& {
        auto* stack = inventory.get_panel_slot_mutable(Inventory::k_panel_hotbar_start + index);
        assert(stack);
        return *stack;
    };
    slot(0) = {B::Bow, 1};
    slot(1) = {B::Arrow, 2};
    inventory.select_index(0);
    Player_Actions::Input input{.seconds=.10f, .tick=100, .eye={0,7,0}, .forward={1,0,0},
        .survival=true, .spectator=false, .left_pressed=false, .right_pressed=true,
        .right_held=true, .drop_request=0};
    const auto use_item = [&] {
        return actions.step_held_item(input, Player_Actions::read_held(input, player, inventory),
                                      actor, blocks, false, [](B, glm::vec3){ return false; });
    };
    assert(use_item());
    assert(std::abs(actions.capture_pose().bow_charge - .1f) < .001f);
    ++input.tick;
    input.right_pressed = false;
    assert(use_item());
    assert(std::abs(actions.capture_pose().bow_charge - .2f) < .001f);
    ++input.tick;
    input.right_held = false;
    assert(use_item());
    assert(slot(1).count == 1 && actions.capture_pose().bow_charge == 0.f);
    std::cout << "PASS bow charges across ticks and commits exactly one arrow on release\n";

    input.right_pressed = input.right_held = true;
    input.seconds = .2f;
    ++input.tick;
    assert(use_item());
    input.right_pressed = input.right_held = false;
    ++input.tick;
    assert(use_item());
    assert(slot(1).count == 1);
    std::cout << "PASS projectile cooldown prevents consumption on blocked release\n";

    input.tick += 20;
    input.right_pressed = input.right_held = true;
    assert(use_item());
    slot(2) = {B::Banded_Shield, 1};
    inventory.select_index(2);
    assert(actions.step_shield(input, Player_Actions::read_held(input, player, inventory), inventory, blocks));
    assert(actions.shield().hand() == Shield_Guard::Hand::Main && actions.capture_pose().use_slot == -1);
    actions.reset_shield();
    assert(actions.shield().hand() == Shield_Guard::Hand::None);
    actions.start_attack(input.tick, .5);
    assert(!actions.attack_available(input.tick) && actions.attack_available(input.tick + 20));
    actions.reset_for_world();
    assert(actions.attack_available(0));
    std::cout << "PASS shield cancels charge; world epoch clears attack cooldown\n";

    slot(3) = {B::Stone, 3};
    inventory.select_index(3);
    input.drop_request = 1;
    actions.drop(input, actor);
    assert(slot(3).count == 2);
    input.drop_request = 2;
    input.spectator = true;
    actions.drop(input, actor);
    assert(slot(3).count == 2);
    input.spectator = false;
    actions.drop(input, actor);
    assert(slot(3).is_empty());
    int discarded_stone = 0;
    for (const auto& drop : drops.get_items()) if (drop.stack.type == B::Stone) discarded_stone += drop.stack.count;
    assert(discarded_stone == 3);
    std::cout << "PASS discard one, discard whole stack and spectator gate\n";
    check_container_binding();
}
