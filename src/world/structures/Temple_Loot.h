#ifndef OPTICRAFT_TEMPLE_LOOT_H
#define OPTICRAFT_TEMPLE_LOOT_H

#include "world/blocks/Block_Entity.h"
#include "world/structures/Dungeon_Regions.h"
#include "world/structures/Temple_Layout.h"
#include "world/enchanting/Enchanting.h"
#include <utility>
#include <array>
#include <cstdint>

namespace Temple_Loot {
inline void fill(Block_Entity& entity,uint32_t seed,int x,int y,int z){
    if(entity.type!=Block_Entity_Type::Chest || entity.slots.size()!=Block_Entity_Slots::chest)return;
    constexpr std::array<Block_Types,13> pool={
        Block_Types::Gold_Ingot,Block_Types::Iron_Ingot,Block_Types::Copper_Ingot,
        Block_Types::Lapis_Lazuli,Block_Types::Rare_Mineral,Block_Types::Diamond,
        Block_Types::Rift_Crystal,Block_Types::Sun_Stone,Block_Types::Cave_Crystal,
        Block_Types::Torch,Block_Types::Bread,Block_Types::Arrow,Block_Types::Book
    };
    uint64_t h=Dungeon_Regions::mix(uint64_t(seed)^0x54454d504c454c4full);
    h=Dungeon_Regions::mix(h^uint32_t(x));h=Dungeon_Regions::mix(h^uint32_t(y));
    h=Dungeon_Regions::mix(h^uint32_t(z));
    const int count=4+int(h%5u);
    const int start=int((h>>8)%Block_Entity_Slots::chest);
    for(int i=0;i<count;++i){
        h=Dungeon_Regions::mix(h);
        const auto t=pool[size_t(h%pool.size())];
        const bool rare=t==Block_Types::Diamond||t==Block_Types::Rift_Crystal||t==Block_Types::Rare_Mineral;
        entity.slots[size_t((start+i*7)%int(Block_Entity_Slots::chest))]=Item_Stack{t,rare?1:1+int((h>>16)%5u)};
    }
    // Rare treasure rolls in a spare slot, without replacing existing loot.
    const auto fruit=Dungeon_Regions::mix(h^0x6175726561746564ull);
    if(fruit%10u==0u)
        entity.slots[size_t((start+count*7)%int(Block_Entity_Slots::chest))]=Item_Stack{Block_Types::Enchanted_Golden_Apple,1};
}

// Separate sequence: legacy structures retain their original table and seed.
inline void fill_detected(Block_Entity& entity,uint32_t seed,int x,int y,int z,Temple_Chest_Info chest){
    using B=Block_Types;
    if(chest.kind==Temple_Kind::Legacy){fill(entity,seed,x,y,z);return;}
    if(entity.type!=Block_Entity_Type::Chest || entity.slots.size()!=Block_Entity_Slots::chest)return;
    for(const auto& slot:entity.slots)if(!slot.is_empty())return;
    if(chest.kind==Temple_Kind::SnowShelter&&chest.healing_stash){
        entity.slots[3]={B::Golden_Apple,1};
        entity.slots[11]={B::Weakness_Splash,1};
        entity.slots[19]={B::Weakness_Splash,1};
        return;
    }
    struct Entry {B item; int lo,hi;};
    using Table=std::array<Entry,7>;
    constexpr Table jungle={{{B::Glow_Berry,2,5},{B::Jungle_Sapling,1,2},{B::Gold_Ingot,1,3},
        {B::Arrow,3,6},{B::Woven_Cord,1,3},{B::Bone_Meal,2,5},{B::Lapis_Lazuli,1,3}}};
    constexpr Table relic={{{B::Lapis_Lazuli,3,6},{B::Gold_Ingot,2,5},{B::Rare_Mineral,1,1},
        {B::Book,1,2},{B::Cave_Crystal,1,2},{B::Mob_Name_Tag,1,1},{B::Iron_Ingot,2,5}}};
    constexpr Table marsh={{{B::Empty_Flask,1,1},{B::Cooked_Fish,2,4},{B::Sugar,1,4},
        {B::Woven_Cord,2,5},{B::Mushroom,1,3},{B::Slimeball,1,2},{B::Feather,1,3}}};
    constexpr Table snow={{{B::Leather_Boots,1,1},{B::Torch,4,9},{B::Coal,2,5},{B::Bread,1,3},
        {B::Spruce_Sapling,1,2},{B::Leather,1,3},{B::Cooked_Porkchop,1,3}}};
    constexpr Table forest={{{B::Wheat_Seeds,2,5},{B::Apple,2,4},{B::Shears,1,1},{B::Carrot,1,4},
        {B::Birch_Sapling,1,2},{B::Leather,1,3},{B::Iron_Ingot,1,3}}};
    constexpr Table workshop={{{B::Coal,2,5},{B::Leather,1,3},{B::Copper_Ingot,2,4},
        {B::Torch,2,6},{B::Woven_Cord,1,3},{B::Book,1,1},{B::Stick,2,5}}};
    constexpr Table watch={{{B::Iron_Ingot,1,3},{B::Torch,4,8},{B::Coal,2,4},
        {B::Feather,2,4},{B::Copper_Ingot,2,5},{B::Arrow,3,6},{B::Woven_Cord,1,3}}};
    constexpr Table stores={{{B::Book,1,2},{B::Rift_Crystal,1,2},{B::Lapis_Lazuli,2,6},
        {B::Cave_Crystal,1,2},{B::Gold_Ingot,1,4},{B::Mob_Name_Tag,1,1},{B::Rare_Mineral,1,1}}};
    constexpr Table cistern_supplies={{{B::Bread,1,3},{B::Torch,3,7},{B::Empty_Flask,1,1},
        {B::Iron_Ingot,1,3},{B::Copper_Ingot,2,4},{B::Woven_Cord,1,2},{B::Coal,2,4}}};
    constexpr Table cistern_vault={{{B::Lapis_Lazuli,2,5},{B::Cave_Crystal,1,2},{B::Iron_Ingot,2,4},
        {B::Book,1,2},{B::Golden_Apple,1,1},{B::Mob_Name_Tag,1,1},{B::Rare_Mineral,1,1}}};
    Entry guaranteed{B::Air,0,0};Table choices{};
    const bool secret=chest.kind==Temple_Kind::JungleShrine && chest.hidden;
    const bool cellar=chest.kind==Temple_Kind::ForestLodge && chest.hidden;
    switch(chest.kind){
        case Temple_Kind::JungleShrine:
            guaranteed=secret?Entry{B::Golden_Apple,1,1}:Entry{B::Melon_Seeds,1,3};
            choices=secret?relic:jungle;break;
        case Temple_Kind::MarshHut:guaranteed={B::Fishing_Rod,1,1};choices=marsh;break;
        case Temple_Kind::SnowShelter:guaranteed={B::Baked_Potato,2,4};choices=snow;break;
        case Temple_Kind::ForestLodge:
            guaranteed=cellar?Entry{B::Iron_Ingot,2,4}:Entry{B::Pumpkin_Seeds,1,3};
            choices=cellar?workshop:forest;break;
        case Temple_Kind::Heathwatch:
            guaranteed=chest.hidden?(chest.upper_prize?Entry{k_life_charm_item,1,1}:Entry{B::Gold_Ingot,2,4}):Entry{B::Bread,1,3};
            choices=chest.hidden?stores:watch;break;
        case Temple_Kind::DryCistern:
            guaranteed=chest.hidden?Entry{B::Gold_Ingot,2,4}:Entry{B::Bread,2,4};
            choices=chest.hidden?cistern_vault:cistern_supplies;break;
        default:return;
    }
    uint64_t h=Dungeon_Regions::mix(uint64_t(seed)^0x4c414e444d415201ull^uint64_t(chest.kind));
    h=Dungeon_Regions::mix(h^uint32_t(x));h=Dungeon_Regions::mix(h^uint32_t(y));
    h=Dungeon_Regions::mix(h^uint32_t(z)^uint64_t(secret||cellar));
    const size_t first=h%Block_Entity_Slots::chest;
    size_t next=0;
    auto push=[&](Entry e){
        h=Dungeon_Regions::mix(h);
        entity.slots[(first+next++*7)%Block_Entity_Slots::chest]=
            Item_Stack{e.item,e.lo+int(h%uint64_t(e.hi-e.lo+1))};
    };
    push(guaranteed);
    if(chest.kind==Temple_Kind::ForestLodge && !cellar){
        push({B::Wooden_Bowl,1,1});
        push({B::Mushroom,1,2});
    }
    if(chest.kind==Temple_Kind::MarshHut){
        // One local batch, not a renewable source of Nether ingredients.
        push({B::Alchemy_Base,1,1});
        push({B::Cinder_Salt,1,1});
        push({B::Raw_Fish,1,1});
    }
    const size_t count=(secret||(chest.kind==Temple_Kind::DryCistern&&chest.hidden))?4:3;
    for(size_t i=0;i<count;++i){
        h=Dungeon_Regions::mix(h);
        std::swap(choices[i],choices[i+h%(choices.size()-i)]);
        push(choices[i]);
    }
    if(secret && Dungeon_Regions::mix(h^0x4441574e44495343ull)%8u==0u)push({B::Dawn_Disc,1,1});
    // This optional book is visible before applying it. The detached secret
    // vault is initialized only once. The old slots and RNG order are intact.
    const auto treasure=chest.kind==Temple_Kind::DryCistern&&chest.hidden
        ? Enchanting::Kind::Stone_Oath
        : chest.kind==Temple_Kind::Heathwatch&&chest.hidden&&!chest.upper_prize
            ? Enchanting::Kind::Fading_Trace : Enchanting::Kind::Invalid;
    if(treasure!=Enchanting::Kind::Invalid){
        for(auto& slot:entity.slots)if(slot.is_empty()){
            Item_Stack book{B::Book,1};
            // Fresh plain one-count book; no registry lookup or old item
            // metadata to validate at this authored treasure boundary.
            Enchanting::commit_level(book,treasure,1);
            slot=std::move(book);
            break;
        }
    }
}
}
#endif
