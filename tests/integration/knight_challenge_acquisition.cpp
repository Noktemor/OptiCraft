// The former Stage 122 acquisition route is now retired.
// Build against the game objects with tools/link_mesh_fixture.py.
#include "rendering/atlas/Atlas_Registry.h"
#include "world/crafting/Recipe.h"
#include "world/blocks/Container_Session.h"
#include "world/storage/Inventory_Codec.h"
#include "commands/Command_System.h"
#include "utils/text/Localization.h"
#include <algorithm>
#include <array>
#include <iostream>
#include <stdexcept>
static void check(bool v,const char* msg){if(!v)throw std::runtime_error(msg);}
int main(){
    using B=Block_Types;
    constexpr auto seal=B::Knight_Challenge_Seal;
    static_assert(static_cast<Block_ID>(seal)==1259&&static_cast<Block_ID>(B::Knight_Spawn_Egg)==500);
    check(Atlas_Registry::get_instance().load_all("assets/atlases",false)==2,"native CPU atlas loading");
    check(Block_Registry::get_instance().get_block_id("Challenge Seal")==1259,"registry stable ID");
    const auto& props=get_block_props(seal);
    check(props.is_item&&!props.is_solid&&!props.show_in_creative&&props.uv_top.z>0.f&&props.uv_top.w>0.f,
          "registered old icon, inert non-placeable item hidden from Creative");
    check(Localization::get().set_language("ru")&&tr("block.challenge_seal")=="Старая печать вызова","RU caption");
    check(Localization::get().set_language("en")&&tr("block.challenge_seal")=="Old Challenge Seal","EN caption");
    auto& recipes=Recipe_Registry::get_instance();
    bool rift=false;
    for(const auto& r:recipes.entries()){
        check(r.name!="knight_challenge_seal"&&r.output_type!=seal,"no alternative old seal recipe");
        if(r.name=="rift_watch_sigil")rift=r.output_type==B::Rift_Watch_Sigil;
    }
    check(rift,"unrelated Rift Watch recipe retained");
    const std::array<B,9> pattern{B::Air,B::Bone,B::Air,B::Iron_Ingot,B::Emerald,B::Iron_Ingot,B::Iron_Ingot,B::Air,B::Iron_Ingot};
    std::array<Item_Stack,9> grid{};
    for(std::size_t i=0;i<9;++i)if(pattern[i]!=B::Air)grid[i]={pattern[i],1};
    check(!recipes.match(grid),"former actual craft layout is not accepted");
    Inventory player;player.set_mode(Game_Mode::Survival);
    Block_Entity table;table.type=Block_Entity_Type::Crafting_Table;table.slots.assign(grid.begin(),grid.end());
    Container_Session session;session.open(table);
    check(session.peek_crafting_output().is_empty(),"no ghost Crafting Table preview");
    session.click_slot(Container_Session::k_output_slot,player);
    check(session.close(player)&&!player.has_resource(seal),"empty result cannot grant a seal");
    for(std::size_t i=0;i<9;++i)check(table.slots[i].type==grid[i].type&&table.slots[i].count==grid[i].count,
             "failed craft retains every ingredient");
    player.deserialize("sel 0\nh 0 1259 2\nh 1 500 1\n");
    check(player.get_selected_block()==seal&&player.get_hotbar_slot(0).count==2&&player.get_hotbar_slot(1).type==B::Knight_Spawn_Egg,
          "authentic legacy inventory and Knight Egg decode");
    const auto codec=World_Transaction::item_bytes(player.get_hotbar_slot(0));
    const auto after=codec?World_Transaction::item_state(*codec):std::nullopt;
    check(after&&after->type==seal&&after->count==2,"old item also survives packed/nested storage");
    player.set_mode(Game_Mode::Creative);
    bool egg=false;
    unsigned slots=0;
    for(std::size_t cat=0;cat<Inventory::k_creative_category_count;++cat){
        player.set_creative_category(cat);
        const auto pages=player.get_page_count();
        for(std::size_t page=0;page<pages;++page){
            for(std::size_t slot=0;slot<Inventory::k_palette_slots;++slot){
                const auto item=player.get_palette_slot(slot);
                ++slots;
                check(item.type!=seal,"retired ID not available anywhere in Creative palette");
                egg|=item.type==B::Knight_Spawn_Egg;
            }
            player.next_page();
        }
    }
    check(egg,"Knight Spawn Egg is still listed in the actual Creative palette");
    const auto old=get_command_completions("/give challenge_seal");
    const auto normal=get_command_completions("/give knight_spawn_egg");
    check(old.empty()&&std::ranges::find(normal,"/give knight_spawn_egg")!=normal.end(),"command list excludes Seal but not egg");
    std::cout<<"PASS retired recipe and all "<<slots
             <<" Creative slots; old inventory and packed saved item accepted; Knight Egg and Rift Watch remain\n";
}
