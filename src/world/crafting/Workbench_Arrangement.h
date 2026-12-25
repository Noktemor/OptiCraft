#pragma once

#include "entities/player/Item_Stack_Transfer.h"
#include "world/crafting/Recipe_Book.h"
#include "world/blocks/Cake_Rules.h"
#include "world/crafting/Document_Copy.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <new>
#include <span>
#include <type_traits>

namespace Workbench_Arrangement {
namespace Detail {
    constexpr auto cells=std::size_t{9};
    constexpr auto stock=Inventory::k_panel_slot_count;
    constexpr auto units=stock*cells;
    static_assert(stock<=64);

    inline bool plain_stock(const Item_Stack& item,const Block_Registry& blocks) noexcept {
        if(item.is_empty()||is_player_book(item.type)||item.type==Block_Types::Enchanted_Book||
           item.type==k_filled_survey_map)return false;
        const auto id=static_cast<Block_ID>(item.type);
        return blocks.is_known(id)&&!blocks.is_reserved(id)&&item.count<=max_stack_for(item.type)&&
            Item_Stack_Transfer::same(item,Item_Stack{item.type,1});
    }
    inline bool blank(const Item_Stack& item) noexcept {
        // Do not overwrite a malformed empty stack carrying hidden metadata.
        return item.count==0&&Item_Stack_Transfer::same(item,Item_Stack{});
    }
    inline bool valid_shape(const Recipe& recipe,const Recipe_Registry& registry) {
        if(!recipe.shapeless){
            if(recipe.shaped_width<1||recipe.shaped_width>3||
               recipe.shaped_height<1||recipe.shaped_height>3)return false;
            for(int i=0;i<recipe.shaped_width*recipe.shaped_height;++i){
                const int tag=recipe.shaped_tags[i];
                if(tag<-1||(tag>=0&&(recipe.shaped_grid[i]!=Block_Types::Air||
                                    registry.tag_members(tag).empty())))return false;
            }
            return true;
        }
        int count=0;
        for(const auto& [item,n]:recipe.ingredients){
            if(item==Block_Types::Air||n<1||n>int(cells)-count)return false;
            count+=n;
        }
        for(const auto& [tag,n]:recipe.tag_ingredients){
            if(registry.tag_members(tag).empty()||n<1||n>int(cells)-count)return false;
            count+=n;
        }
        return count>0;
    }
    inline bool accepts(const Recipe_Book::Ingredient& need,Block_Types item,const Recipe& recipe,
                        const Recipe_Registry& registry) {
        if(need.tag<0)return need.item==item;
        const auto member=[&](int tag){
            const auto types=registry.tag_members(tag);
            return std::find(types.begin(),types.end(),item)!=types.end();
        };
        if(!member(need.tag))return false;
        if(!recipe.shapeless)return true;
        // Existing canonical shapeless matching consumes exact types first and
        // then every remaining stack belonging to each tag, in declared order.
        if(std::any_of(recipe.ingredients.begin(),recipe.ingredients.end(),
                       [&](const auto& exact){return exact.first==item;}))return false;
        for(const auto& [tag,_]:recipe.tag_ingredients){
            if(tag==need.tag)return true;
            if(member(tag))return false;
        }
        return false;
    }

    // Expand each source slot to at most nine units. Augmenting paths avoid
    // treating a flexible tag as already committed before a later exact cell.
    // No search allocates; at most nine roots, nine matched cells and 324 units.
    template<std::size_t Sources>
    inline bool assign(const std::array<uint64_t,cells>& edges,
                       const std::array<uint8_t,Sources>& capacity,
                       std::array<uint8_t,cells>& from) noexcept {
        static_assert(Sources<=64);
        constexpr auto units=Sources*cells;
        std::array<uint8_t,units> slots{};
        std::array<int8_t,units> owners{};
        owners.fill(-1);
        std::size_t size=0;
        for(std::size_t s=0;s<Sources;++s)for(uint8_t i=0;i<capacity[s]&&i<cells;++i)slots[size++]=uint8_t(s);
        const auto link=[&](auto&& link,std::size_t cell,std::array<bool,units>& seen)->bool {
            // Prefer a free unit over displacing another ingredient.
            for(std::size_t i=0;i<size;++i){
                if(owners[i]>=0||seen[i]||!(edges[cell]&(uint64_t{1}<<slots[i])))continue;
                seen[i]=true;
                owners[i]=int8_t(cell);return true;
            }
            for(std::size_t i=0;i<size;++i){
                if(owners[i]<0||seen[i]||!(edges[cell]&(uint64_t{1}<<slots[i])))continue;
                seen[i]=true;
                if(link(link,std::size_t(owners[i]),seen)){owners[i]=int8_t(cell);return true;}
            }
            return false;
        };
        for(std::size_t i=0;i<cells;++i){
            if(!edges[i])continue;
            std::array<bool,units> seen{};
            if(!link(link,i,seen))return false;
        }
        for(std::size_t i=0;i<size;++i)if(owners[i]>=0)from[std::size_t(owners[i])]=slots[i];
        return true;
    }
} // namespace Detail

// Run on the owning simulation thread only. The caller validates the real
// table binding, presented recipe ID, and EMPTY Container_Session cursor.
// This only moves one plain ingredient per cell; output is still a normal
// craft click. The bounds/stock/pattern/result are checked before any move.
inline bool prepare(const Recipe& desired,Inventory& inventory,std::span<Item_Stack> target) {
    using namespace Detail;
    static_assert(std::is_nothrow_move_assignable_v<Item_Stack>);
    if(inventory.get_mode()!=Game_Mode::Survival||inventory.has_carried_stack()||
       inventory.has_pending_container_return()||target.size()!=cells||
       !std::all_of(target.begin(),target.end(),blank))return false;
    try {
        const auto& recipes=Recipe_Registry::get_instance();
        const auto entries=recipes.entries();
        // Recipe data referenced by UI must be an actual immutable registry entry.
        if(std::none_of(entries.begin(),entries.end(),[&](const Recipe& r){return &r==&desired;})||
           desired.output_type==Block_Types::Air||desired.output_count<1||
           desired.output_count>max_stack_for(desired.output_type)||
           !valid_shape(desired,recipes))return false;
        const auto& blocks=Block_Registry::get_instance();
        std::array<Item_Stack*,stock> source{};
        std::array<uint8_t,stock> capacity{};
        for(std::size_t i=0;i<stock;++i){
            const auto slot=inventory.get_panel_slot_mutable(i);
            if(!slot||std::any_of(target.begin(),target.end(),[&](const Item_Stack& t){return &t==slot;}))
                return false;
            source[i]=slot;
            if(plain_stock(*slot,blocks))capacity[i]=uint8_t(std::min(slot->count,int(cells)));
        }

        const auto pattern=Recipe_Book::pattern(desired);
        std::array<uint64_t,cells> edges{};
        bool any=false;
        for(std::size_t cell=0;cell<cells;++cell){
            const auto& need=pattern[cell];
            if(need.item==Block_Types::Air&&need.tag<0)continue;
            any=true;
            for(std::size_t s=0;s<stock;++s)
                if(capacity[s]&&accepts(need,source[s]->type,desired,recipes))edges[cell]|=uint64_t{1}<<s;
            if(!edges[cell])return false;
        }
        if(!any)return false;

        std::array<uint8_t,cells> from{};
        if(!assign(edges,capacity,from))return false;
        std::array<Item_Stack,cells> staged{};
        std::array<uint8_t,stock> spent{};
        for(std::size_t cell=0;cell<cells;++cell)if(edges[cell]){
            const auto s=from[cell];
            staged[cell]=Item_Stack{source[s]->type,1};
            ++spent[s];
        }
        // Decline shadowed recipes rather than transferring ingredients that
        // would give a different canonical selection. Ordinary manual crafting
        // retains its original precedence and no output is issued here.
        if(Document_Copy::plan(staged)||recipes.match(staged)!=&desired||
           !Cake_Rules::valid_grid(desired.output_type,staged))return false;

        for(std::size_t s=0;s<stock;++s)if(spent[s]){
            source[s]->count-=spent[s];
            if(source[s]->count==0)*source[s]=Item_Stack{};
        }
        for(std::size_t cell=0;cell<cells;++cell)target[cell]=std::move(staged[cell]);
        return true;
    } catch (const std::bad_alloc&) {
        return false; // only read-only planning operates before the no-throw commit
    }
}
} // namespace Workbench_Arrangement
