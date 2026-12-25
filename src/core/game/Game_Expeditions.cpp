#include "world/crafting/Recipe_Discovery.h"
#include "utils/profiling/Profiler.h"
#include "core/game/Game.h"

#include "core/game/Hud_Item_Slot.h"
#include "core/game/Familiar_Item_Names.h"
#include "utils/configs/Config_Camera.h"
#include "utils/configs/Config_Capture.h"
#include "utils/configs/Config_Effects.h"
#include "utils/configs/Config_Items.h"
#include "utils/configs/Config_Mobs.h"
#include "utils/configs/Config_Player.h"
#include "utils/configs/Config_Render.h"
#include "utils/configs/Config_Window.h"
#include "utils/configs/Config_World.h"
#include "utils/logging/Logger.h"
#include "utils/text/Localization.h"
#include "world/enchanting/Enchant_Catalog.h"
#include "utils/text/Utf8.h"
#include "world/crafting/Recipe_Book.h"
#include "world/crafting/Workbench_Arrangement.h"
#include "world/storage/Diagnostic_Inventory_Edit.h"
#include "world/structures/Dungeon_Layout.h"
#include "world/structures/Dungeon_Regions.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <glm/gtc/matrix_transform.hpp>
#include <optional>
#include <string_view>
#include <utility>

void Game::tick_expedition() {
    // At 20 TPS two matching observations are separated by half a second.
    // Chunk generation state is observed, never advanced by the journal.
    if (m_tick.current_tick()%10!=0 || !m_expedition.available()) return;
    if (!m_player_ptr || !m_chunk_manager_ptr || !m_world_generator ||
        m_spectator || m_player_ptr->get_health()<=0 ||
        m_world_session.transition().pending()) {
        m_expedition.break_continuity();return;
    }
    const auto p=m_player_ptr->get_position();
    if (!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||
        glm::any(glm::greaterThan(glm::abs(p),glm::vec3(Expedition_Journal::max_coordinate)))) {
        m_expedition.break_continuity();return;
    }
    const glm::ivec3 b(glm::floor(p));
    const auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(b.x,b.y,b.z);
    if(!m_chunk_manager_ptr->is_chunk_loaded(c.x,c.y,c.z)) {
        m_expedition.break_continuity();return;
    }
    const auto& dim=get_dimension_info(m_world_generator->get_dimension_id());
    std::string named;
    std::string_view place;
    if(dim.terrain==Terrain_Mode::Noise) {
        const auto id=m_world_generator->try_biome_id(b.x,b.y,b.z);
        if(!id) {m_expedition.break_continuity();return;}
        place=biome_name(*id);
    } else if(dim.terrain==Terrain_Mode::Nether) {
        named=m_world_generator->get_biome_name(b.x,b.y,b.z);
        place=named;
    } else place=dim.display_name;
    if(const auto* e=m_expedition.observe(m_world_session.settings().dimension,place,{b.x,b.y,b.z},
                                          m_day_night_cycle.get_day_count())) {
        award_advancement(Advancements::Id::Scout);
        const auto n=m_expedition.entries().size();
        push_chat_message("Atlas: discovered "+e->place+" (#"+std::to_string(n)+")");
        if(n==1&&m_world_session.settings().dimension=="overworld"&&m_crypts.available())
            push_chat_message("Press F6 for expeditions and biome discoveries.");
    }
}

bool Game::expedition_command(std::string_view sub,std::size_t number,std::string& reply) {
    if(!m_expedition.available()) {
        reply="Atlas unavailable. The saved journal was left unchanged.";
        return false;
    }
    const auto& entries=m_expedition.entries();
    if(entries.empty()) {reply="Atlas is empty. Explore a loaded biome to discover it.";return true;}
    if(sub=="list") {
        constexpr std::size_t page_size=6;
        const auto pages=(entries.size()+page_size-1)/page_size;
        if(!number||number>pages) {
            reply="Atlas pages: 1-"+std::to_string(pages);return false;
        }
        reply="Atlas "+std::to_string(number)+"/"+std::to_string(pages)+
              " | "+std::to_string(entries.size())+" discoveries";
        for(auto i=(number-1)*page_size;i<std::min(number*page_size,entries.size());++i) {
            const auto& e=entries[i];
            reply+="\n#"+std::to_string(i+1)+" "+e.place+" ["+e.dimension+"]";
        }
        return true;
    }
    if(sub=="latest") number=entries.size();
    const auto* e=m_expedition.find(number);
    if(!e) {reply="Unknown atlas discovery. Use /atlas list.";return false;}
    if(sub=="mark") {
        if(e->dimension!=m_world_session.settings().dimension) {
            reply="Discovery is in "+e->dimension+". Switch dimensions before placing its marker.";
            return false;
        }
        auto& m=minimap_for_commands();
        const auto name="Atlas "+std::to_string(number);
        const glm::vec3 pos(e->block[0]+.5f,e->block[1],e->block[2]+.5f);
        if(const auto* marker=m.find_named(name)) {
            if(marker->pos==pos) {reply="Waypoint already marked: "+name;return true;}
            reply="Waypoint name already in use: "+name;return false;
        }
        if(!m.add_named(pos,name)) {reply="Could not create atlas waypoint.";return false;}
        reply="Waypoint added: "+name+" ("+e->place+")";
        return true;
    }
    reply="Atlas #"+std::to_string(number)+" "+e->place+" ["+e->dimension+"]"+
          " | first visit day "+std::to_string(e->day);
    if(m_minimap.coordinates)
        reply+="\n"+std::to_string(e->block[0])+", "+std::to_string(e->block[1])+", "+std::to_string(e->block[2]);
    return true;
}


namespace {
using Crypt_Point=Crypt_Expeditions::Point;
std::string crypt_xyz(const Crypt_Point& p) {
    return std::to_string(p[0])+", "+std::to_string(p[1])+", "+std::to_string(p[2]);
}
std::optional<Crypt_Point> crypt_feet(glm::vec3 p) {
    for(int i=0;i<3;++i)if(!std::isfinite(p[i])||std::abs(p[i])>Crypt_Expeditions::coordinate_limit)return {};
    return Crypt_Point{int(std::floor(p.x)),int(std::floor(p.y+.04f)),int(std::floor(p.z))};
}
struct Crypt_Objective {
    const char* title;
    const char* hint;
    const Crypt_Point& point;
    unsigned index;
};
Crypt_Objective crypt_objective(const Crypt_Expeditions::Run& a) {
    if(a.sealed)return {"Return to camp","Open F6 to turn in the expedition",a.route.camp,4};
    if(a.lit==7)return {"Silence the guardian","Break the dungeon spawner, then stand nearby",a.route.spawner,3};
    unsigned slot=0;
    while(a.lit&(1u<<slot))++slot;
    return {Crypt_Expeditions::station_names[slot],"Put a torch on the center floor tile",a.route.stations[slot],slot};
}
}

void Game::close_crypt_menu() {
    m_crypt_menu=false;m_crypt_atlas=false;m_crypt_confirm=false;m_notebook_tab=Notebook_Tab::None;
    m_workbench_recipe_book=false;m_workbench_recipe_chunk_instance=0;
    m_recipe_query.clear();m_recipe_matches.clear();m_recipe_page=0;m_advancement_page=0;
    m_crypt_menu_error=false;m_crypt_menu_feedback.clear();
    ++m_crypt_menu_revision;
}

void Game::handle_crypt_menu() {
    using A=Crypt_Menu::Action;
    Simulation_Ui_Action_Inbox::Action action;
    action.kind=Simulation_Ui_Action_Inbox::Kind::Expedition_Action;
    const auto& shown=m_frame_input_targets.shown();
    const auto ticket=m_ui_actions.ticket();
    const auto size=get_window_size();
    action.width=size.x;action.height=size.y;
    if(is_key_pressed(GLFW_KEY_ESCAPE)||is_key_pressed(GLFW_KEY_F6))action.expedition=A::Close;
    else if(is_key_pressed(GLFW_KEY_BACKSPACE)&&shown.expedition&&shown.expedition->recipes&&
            shown.expedition_generation==ticket.generation)
        action.kind=Simulation_Ui_Action_Inbox::Kind::Recipe_Backspace;
    else if(is_key_pressed(GLFW_KEY_DELETE)&&shown.expedition&&shown.expedition->recipes&&
            shown.expedition_generation==ticket.generation){
        action.expedition=A::Clear_Query;action.expedition_revision=shown.expedition->revision;
    }
    else if(is_mouse_button_pressed(GLFW_MOUSE_BUTTON_LEFT)&&shown.expedition&&
            shown.expedition_generation==ticket.generation&&
            size.x==shown.expedition_width&&size.y==shown.expedition_height){
        const auto cursor=get_cursor_position();
        const int hit=Crypt_Menu::Layout::fit(size.x,size.y).hit(cursor.x,cursor.y);
        if(hit<0||!shown.expedition->buttons[hit].enabled)return;
        action.expedition=shown.expedition->buttons[hit].action;
        action.expedition_revision=shown.expedition->revision;
    } else return;
    if(m_ui_actions.post(ticket,std::move(action))==Simulation_Ui_Action_Inbox::Post_Result::Queue_Full)
        LOG_WARN("Expedition panel input queue full");
}

namespace {
const std::vector<Recipe_Book::Card>& recipe_notebook_cards(){
    static const auto cards=Recipe_Book::cards();
    return cards;
}
const char* familiar_recipe_key(const Recipe_Book::Card& card){
    const auto type=card.craft?card.craft->output_type:card.heat->output;
    // Headings and local searches use the same labels as item tooltips.
    // Recipe identity and the canonical legacy search terms stay untouched.
    switch(type){
    case Block_Types::Wayfarer_Compass:return "item.wayfarer_compass";
    case Block_Types::Solar_Clock:return "item.solar_clock";
    case Block_Types::Might_Arrow:return "item.tipped.1253";
    case Block_Types::Might_Arrow_II:return "item.tipped.1254";
    case Block_Types::Might_Arrow_Extended:return "item.tipped.1255";
    case Block_Types::Weakness_Arrow:return "item.tipped.1266";
    case Block_Types::Weakness_Arrow_Extended:return "item.tipped.1267";
    default:return Familiar_Item_Names::key(type);
    }
}
std::string recipe_notebook_label(const Recipe_Book::Card& card){
    if(const char* key=familiar_recipe_key(card))return tr(key);
    return card.name;
}
std::string familiar_recipe_search(const std::string& value){
    std::string lower;
    for(size_t i=0;i<value.size();){
        auto cp=Utf8::next(value,i);
        if(cp>=0x410&&cp<=0x42f)cp+=0x20;
        if(cp==0x401)cp=0x451;
        Utf8::append(lower,cp);
    }
    return Recipe_Book::normalized(lower);
}
std::string achievement_term(std::string_view kind,std::string_view key){
    return tr("achievement."+std::string(key)+"."+std::string(kind));
}
}

void Game::sync_rift_watch_victory() noexcept {
    if(!m_mobs.take_rift_watch_victory()||m_world_session.settings().dimension!="end")return;
    // Older worlds may already be inside the Rift without the entry stamp.
    // The legitimately completed encounter proves entry in that case too.
    award_advancement(Advancements::Id::Rift);
    award_advancement(Advancements::Id::Rift_Watch);
}

bool Game::milestone_actor_active() const noexcept {
    return m_game_mode==Game_Mode::Survival&&!m_spectator&&m_player_ptr&&m_player_ptr->is_alive()&&
           !m_world_session.transition().pending()&&!m_portal_transit.landing();
}

void Game::award_advancement(Advancements::Id id) noexcept {
    if(m_game_mode!=Game_Mode::Survival||m_spectator)return;
    if(!m_advancements.earn(id,m_day_night_cycle.get_day_count()))return;
    try{
        const auto key=Advancements::entries[static_cast<unsigned>(id)].key;
        push_chat_message(tr("achievement.earned",{achievement_term("title",key)}));
        m_audio.play(Audio::Sound::LevelUp,{},.66f,3,true);
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Advancement] Earned "+std::string(key));
    }catch(...){}
}

void Game::refresh_recipe_matches() {
    const auto& cards=recipe_notebook_cards();
    m_recipe_matches=Recipe_Book::filter(cards,m_recipe_query);
    if(const auto local_query=familiar_recipe_search(m_recipe_query);!local_query.empty()){
        // Keep all old aliases/recipe keys, and let a search find these few
        // new labels in the current language without changing recipe identity.
        for(size_t i=0;i<cards.size();++i)if(const char* key=familiar_recipe_key(cards[i])){
            auto at=std::lower_bound(m_recipe_matches.begin(),m_recipe_matches.end(),i);
            if((at==m_recipe_matches.end()||*at!=i)&&familiar_recipe_search(tr(key)).find(local_query)!=std::string::npos)
                m_recipe_matches.insert(at,i);
        }
    }
    m_recipe_page=0;
    if(std::getenv("OPTICRAFT_CMDFILE")) {
        const auto title=m_recipe_matches.empty()?std::string("(none)"):recipe_notebook_label(cards[m_recipe_matches.front()]);
        LOG_INFO("[Recipe book] "+m_recipe_query+" -> "+std::to_string(m_recipe_matches.size())+" : "+title);
    }
}

Recipe_Craft_Policy Game::craft_policy() const noexcept {
    return {this,[](const void* self,const Recipe* recipe) noexcept {
        const auto& game=*static_cast<const Game*>(self);
        return game.m_game_mode!=Game_Mode::Survival||
            !game.game_rule(World_Game_Rules::Rule::Limited_Crafting)||
            (recipe&&game.m_recipe_knowledge.known(recipe->name));
    }};
}

Recipe_Craft_Notice Game::craft_notice() noexcept {
    return {this,[](void* self,const Recipe* recipe) noexcept {
        static_cast<Game*>(self)->learn_crafted_recipe(recipe);
    },{this,[](const void* self,const Recipe* recipe) noexcept {
        const auto& game=*static_cast<const Game*>(self);
        const bool allowed=game.craft_policy().permits(recipe);
        if(!allowed&&std::getenv("OPTICRAFT_CMDFILE"))try{
            LOG_INFO("[Recipe book] Limited crafting refused "+recipe->name);
        }catch(...){}
        return allowed;
    }}};
}

void Game::learn_inventory_recipes() noexcept {
    if(!m_inventory_ptr||!milestone_actor_active()||!m_recipe_knowledge.available())return;
    try{
        const auto stock=Recipe_Discovery::capture(*m_inventory_ptr);
        if(m_recipe_discovery_seen&&stock==m_recipe_discovery_stock)return;
        const auto count=Recipe_Discovery::discover(stock,m_recipe_knowledge,Recipe_Registry::get_instance());
        m_recipe_discovery_stock=stock;m_recipe_discovery_seen=true;
        if(count&&std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Recipe book] Material discoveries "+std::to_string(count));
    }catch(...){} // A later owner tick retries; material acquisition is never vetoed.
}

void Game::learn_crafted_recipe(const Recipe* recipe) noexcept {
    if(!recipe||m_game_mode!=Game_Mode::Survival||m_spectator)return;
    try {
        if(!m_recipe_knowledge.learn(recipe->name))return;
        if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Recipe book] Discovered "+recipe->name);
        push_chat_message(tr("notebook.recipe_discovered",{get_block_props(recipe->output_type).name}));
    }catch(...){} // The output has already committed; notification is optional.
}

bool Game::arrange_notebook_recipe(){
    using B=Block_Types;
    if(m_game_mode!=Game_Mode::Survival||m_recipe_page>=m_recipe_matches.size())return false;
    const auto* r=recipe_notebook_cards()[m_recipe_matches[m_recipe_page]].craft;
    if(!r)return false;
    if(m_workbench_recipe_book){
        if(!workbench_recipe_owner()||m_container_session.has_carried()||
           !m_recipe_knowledge.known(r->name))return false;
        auto* table=m_container_session.get_entity_mutable();
        // A transfer has two owners. Do not emit an inventory-only diagnostic
        // WAL debit for items placed into the persistent workbench grid.
        if(!Workbench_Arrangement::prepare(*r,*m_inventory_ptr,table->slots))return false;
        if(std::getenv("OPTICRAFT_CMDFILE"))try{
            LOG_INFO("[Recipe book] Prepared at workbench "+get_block_props(r->output_type).name);
        }catch(...){}
        close_crypt_menu();
        m_ui_actions.reset_session();
        return true;
    }
    const auto pattern=Recipe_Book::pattern(*r);
    if(!r->shapeless&&(r->shaped_height>2||r->shaped_width>2))return false;
    std::array<Recipe_Book::Ingredient,4> wants{};
    if(r->shapeless){
        std::size_t n=0;
        for(auto p:pattern)if(p.item!=B::Air||p.tag>=0){
            if(n==wants.size())return false;
            wants[n++]=p;
        }
    }else for(std::size_t n=0;n<wants.size();++n)wants[n]=pattern[n+n/2];
    const auto& registry=Recipe_Registry::get_instance();
    std::array<B,4> selected{};
    std::array<Item_Stack,Inventory::k_panel_slot_count> owned{};
    for(std::size_t i=0;i<owned.size();++i)owned[i]=m_inventory_ptr->get_panel_slot(i);
    auto selectable=[](const Item_Stack& s){
        return !s.is_empty()&&!s.damage&&!s.anvil_work&&!s.leather_color&&s.custom_name.empty()&&!Enchanting::has_rank_data(s)&&!s.book;
    };
    const auto assign=[&](auto&& self,std::size_t n)->bool {
        if(n==wants.size())return true;
        const auto w=wants[n];
        if(w.item==B::Air&&w.tag<0)return self(self,n+1);
        const auto tag=registry.tag_members(w.tag);
        std::array<B,Inventory::k_panel_slot_count> seen{};
        std::size_t count=0;
        for(auto& stack:owned){
            if(!selectable(stack)||(w.tag>=0?std::find(tag.begin(),tag.end(),stack.type)==tag.end():stack.type!=w.item))continue;
            if(std::find(seen.begin(),seen.begin()+count,stack.type)!=seen.begin()+count)continue;
            seen[count++]=stack.type;
            selected[n]=stack.type;
            --stack.count;
            if(self(self,n+1))return true;
            ++stack.count;
        }
        selected[n]=B::Air;return false;
    };
    if(!assign(assign,0))return false;
    std::array<Item_Stack,9> grid{};
    for(std::size_t i=0;i<selected.size();++i)if(selected[i]!=B::Air)grid[i+i/2]={selected[i],1};
    const auto* match=registry.match(grid);
    if(!match||match->output_type!=r->output_type||match->output_count!=r->output_count)return false;
    bool prepared=false;
    Diagnostic_Inventory_Edit::apply(*m_inventory_ptr,diagnostic_inventory_observer(),this,
        [&](Inventory& inv){prepared=inv.prepare_craft_grid(selected);});
    if(!prepared)return false;
    if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Recipe book] Prepared "+get_block_props(r->output_type).name);
    close_crypt_menu();
    on_inventory_opened();
    return true;
}

void Game::edit_recipe_search(const Simulation_Ui_Action_Inbox::Action& action) {
    if(action.kind==Simulation_Ui_Action_Inbox::Kind::Recipe_Backspace){
        if(m_recipe_query.empty())return;
        Utf8::pop_back(m_recipe_query);
    } else {
        if(!Utf8::is_supported_by_font(action.codepoint)||Utf8::length(m_recipe_query)>=36)return;
        Utf8::append(m_recipe_query,action.codepoint);
    }
    ++m_crypt_menu_revision;
    refresh_recipe_matches();
}

Crypt_Menu Game::make_crypt_menu() const {
    using A=Crypt_Menu::Action;
    Crypt_Menu out;
    out.atlas=m_crypt_atlas;out.revision=m_crypt_menu_revision;
    out.title=tr(m_workbench_recipe_book?"notebook.workbench_title":"crypt.title");out.close_hint="F6 / Esc";
    out.feedback=m_crypt_menu_feedback;out.error=m_crypt_menu_error;
    const auto button=[&](int i,A op,const char* key,bool enabled=true){out.buttons[i]={op,tr(key),enabled};};
    if(!m_workbench_recipe_book){
        button(0,A::Contracts,"crypt.contracts");
        button(1,A::Atlas,"crypt.atlas");
        button(7,A::Achievements,"notebook.achievements");
    }
    button(2,A::Close,"crypt.close");
    button(6,A::Recipes,"notebook.recipes");
    out.recipes=m_notebook_tab==Notebook_Tab::Recipes;
    out.achievements=m_notebook_tab==Notebook_Tab::Advancements;
    if(out.recipes) {
        const auto total=m_recipe_matches.size();
        out.query=tr("notebook.search")+": "+m_recipe_query+"_";
        button(3,A::Notebook_Prev,"crypt.prev",m_recipe_page>0);
        button(4,A::Notebook_Next,"crypt.next",m_recipe_page+1<total);
        button(5,A::Clear_Query,"notebook.clear",!m_recipe_query.empty());
        if(total==0){out.text[1]=tr("notebook.no_matches");return out;}
        const auto page=std::min(m_recipe_page,total-1);
        const auto& card=recipe_notebook_cards()[m_recipe_matches[page]];
        out.text[1]=std::to_string(page+1)+"/"+std::to_string(total)+"   "+recipe_notebook_label(card);
        out.show_recipe=true;
        for(auto& slot:out.ingredients)slot.empty=true;
        if(const auto* r=card.craft){
            const auto pattern=Recipe_Book::pattern(*r);
            const auto& registry=Recipe_Registry::get_instance();
            unsigned legends=0;
            std::array<int,3> seen{-1,-1,-1};
            for(std::size_t i=0;i<pattern.size();++i){
                const auto& c=pattern[i];
                auto item=c.item;
                if(c.tag>=0){
                    const auto options=registry.tag_members(c.tag);
                    if(!options.empty()){
                        item=options.front();
                        out.tags[i]=true;
                        if(legends<seen.size()&&std::find(seen.begin(),seen.end(),c.tag)==seen.end()){
                            const std::string label="notebook.tag."+std::string(registry.tag_name(c.tag));
                            auto name=tr(label);
                            if(name==label)name=std::string(registry.tag_name(c.tag));
                            seen[legends]=c.tag;
                            out.legend[legends++]="~ "+name;
                        }
                    }
                }
                if(item!=Block_Types::Air)out.ingredients[i]=make_hud_slot(Item_Stack{item,1});
            }
            out.product=make_hud_slot(Item_Stack{r->output_type,r->output_count});
            out.text[2]=tr(r->shapeless?"notebook.shapeless":"notebook.shaped");
            const auto cells=std::ranges::count_if(pattern,[](const auto& c){return c.item!=Block_Types::Air||c.tag>=0;});
            const bool fits=r->shapeless?cells<=4:(r->shaped_width<=2&&r->shaped_height<=2);
            if(m_workbench_recipe_book){
                const bool known=m_recipe_knowledge.known(r->name);
                out.text[3]=tr(known?"notebook.known":"notebook.unknown");
                if(known&&m_game_mode==Game_Mode::Survival)button(5,A::Arrange,"notebook.arrange_workbench");
            }else{
                out.text[3]=tr(fits?"notebook.hand_or_table":"notebook.table");
                if(fits&&m_game_mode==Game_Mode::Survival)button(5,A::Arrange,"notebook.arrange");
            }
        } else {
            const auto& heat=*card.heat;
            out.show_furnace=true;
            out.ingredients[4]=make_hud_slot(Item_Stack{heat.input,1});
            out.product=make_hud_slot(Item_Stack{heat.output,heat.output_count});
            out.text[2]=tr("notebook.furnace")+"   "+std::to_string(static_cast<int>(std::ceil(heat.time_seconds)))+" s";
            out.text[3]=get_block_props(heat.input).name;
        }
        return out;
    }
    if(out.achievements){
        if(!m_advancements.available()){out.text[0]=tr("crypt.unavailable");return out;}
        const auto page=std::min(m_advancement_page,Advancements::visible_ids.size()-1);
        const auto id=Advancements::visible_ids[page];
        const auto& entry=Advancements::entries[static_cast<unsigned>(id)];
        const auto day=m_advancements.day(id);
        out.text[0]=achievement_term("title",entry.key);
        out.text[1]=achievement_term("detail",entry.key);
        const auto need=entry.prerequisite;
        if(day)out.text[2]=tr("achievement.done",{std::to_string(*day)});
        else if(need!=Advancements::Id::Count&&!m_advancements.day(need))
            out.text[2]=tr("achievement.locked",{achievement_term("title",Advancements::entries[static_cast<unsigned>(need)].key)});
        else if(id==Advancements::Id::Breed_All)out.text[2]=tr("achievement.breed_all.progress",{std::to_string(m_advancements.bred_count()),std::to_string(Husbandry::required_count)});
        else if(id==Advancements::Id::Hunt_All)out.text[2]=tr("achievement.hunt_all.progress",{std::to_string(m_advancements.hunted_count()),std::to_string(Hunting::required_count)});
        else out.text[2]=tr("achievement.pending");
        out.text[3]=std::to_string(page+1)+"/"+std::to_string(Advancements::visible_ids.size())+
            "   |   "+(entry.rift_step?tr("achievement.rift_route",{std::to_string(entry.rift_step)}):
            tr("achievement.total",{std::to_string(m_advancements.count()),std::to_string(Advancements::visible_ids.size())}));
        button(3,A::Notebook_Prev,"crypt.prev",page>0);
        button(4,A::Notebook_Next,"crypt.next",page+1<Advancements::visible_ids.size());
        return out;
    }
    const bool allowed=m_player_ptr&&m_player_ptr->is_alive()&&!m_spectator&&!m_world_session.transition().pending();
    const bool overworld=m_world_session.settings().dimension=="overworld";
    if(m_crypt_atlas){
        const auto& entries=m_expedition.entries();
        if(!m_expedition.available()){out.text[0]=tr("crypt.unavailable");return out;}
        if(entries.empty()){out.text[0]=tr("crypt.atlas_empty");return out;}
        const auto n=std::clamp(m_crypt_atlas_entry,std::size_t(1),entries.size());
        const auto& e=entries[n-1];
        out.text[0]=std::to_string(n)+"/"+std::to_string(entries.size())+"   "+e.place;
        out.text[1]=e.dimension+"  |  "+tr("crypt.day")+" "+std::to_string(e.day);
        if(m_minimap.coordinates)out.text[2]=crypt_xyz(e.block);
        const bool current=e.dimension==m_world_session.settings().dimension;
        if(!current)out.text[3]=tr("crypt.other_dimension");
        button(3,A::Prev,"crypt.prev",n>1);
        button(4,A::Next,"crypt.next",n<entries.size());
        button(5,A::Atlas_Mark,"crypt.mark",allowed&&current);
        return out;
    }
    if(!m_crypts.available()){out.text[0]=tr("crypt.unavailable");return out;}
    if(m_crypt_confirm){
        out.text[0]=tr("crypt.confirm_title");
        out.text[1]=tr("crypt.confirm_detail");
        button(3,A::Cancel,"crypt.keep");
        button(5,A::Confirm,"crypt.abandon");
        return out;
    }
    if(m_crypt_search){
        out.text[0]=tr("crypt.searching");
        out.text[1]=tr("crypt.camp")+": "+crypt_xyz(m_crypt_search->camp);
        button(5,A::Abandon,"crypt.abandon");
        return out;
    }
    if(const auto& a=m_crypts.active()){
        const auto o=crypt_objective(*a);
        const char* titles[]={"crypt.vestibule","crypt.gallery","crypt.archive","crypt.guardian","crypt.return"};
        const char* hints[]={"crypt.torch","crypt.torch","crypt.torch","crypt.spawner","crypt.report_hint"};
        out.text[0]=tr(titles[o.index])+"  |  "+crypt_xyz(o.point);
        out.text[1]=overworld?tr(hints[o.index]):tr("crypt.other_dimension");
        out.text[2]=tr("crypt.signals")+": "+std::to_string(std::popcount(a->lit))+"/3";
        out.text[3]=tr("crypt.camp")+": "+crypt_xyz(a->route.camp);
        const auto p=m_player_ptr?crypt_feet(m_player_ptr->get_position()):std::nullopt;
        button(3,A::Mark,"crypt.mark",allowed&&overworld);
        button(4,A::Report,"crypt.report",allowed&&overworld&&a->sealed&&p&&
            Crypt_Expeditions::near(*p,a->route.camp,10,3));
        button(5,A::Abandon,"crypt.abandon");
        return out;
    }
    out.text[0]=tr("crypt.no_contract");
    out.text[1]=overworld?tr("crypt.supplies"):tr("crypt.other_dimension");
    out.text[2]=tr("crypt.completed")+": "+std::to_string(m_crypts.completed());
    if(m_crypts.exhausted())out.text[3]=tr("crypt.full");
    else if(allowed&&overworld&&(!m_player_ptr->is_on_ground()||m_mobs.is_riding()))
        out.text[3]=tr("crypt.ground");
    button(3,A::Start,"crypt.start",allowed&&overworld&&!m_crypts.exhausted()&&
        m_player_ptr->is_on_ground()&&!m_mobs.is_riding());
    return out;
}

void Game::apply_crypt_menu(const Simulation_Ui_Action_Inbox::Action& input) {
    using A=Crypt_Menu::Action;
    const auto action=input.expedition;
    if(action==A::Close){close_crypt_menu();m_ui_actions.reset_session();return;}
    if(input.expedition_revision!=m_crypt_menu_revision||action==A::None)return;
    const auto menu=make_crypt_menu();
    if(!(action==A::Clear_Query&&menu.recipes)&&
       !std::ranges::any_of(menu.buttons,[&](const auto& b){return b.action==action&&b.enabled;}))return;
    ++m_crypt_menu_revision;
    m_crypt_menu_error=false;m_crypt_menu_feedback.clear();
    switch(action){
        case A::Contracts: m_notebook_tab=Notebook_Tab::None;m_crypt_atlas=false;m_crypt_confirm=false;return;
        case A::Atlas: m_notebook_tab=Notebook_Tab::None;m_crypt_atlas=true;m_crypt_confirm=false;return;
        case A::Recipes:
            if(m_notebook_tab!=Notebook_Tab::Recipes){
                m_notebook_tab=Notebook_Tab::Recipes;m_crypt_atlas=false;m_crypt_confirm=false;
                refresh_recipe_matches();
            }
            return;
        case A::Achievements:
            m_notebook_tab=Notebook_Tab::Advancements;m_crypt_atlas=false;m_crypt_confirm=false;
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO("[Advancement menu] "+std::to_string(m_advancements.count())+" earned");
            return;
        case A::Notebook_Prev:
            if(m_notebook_tab==Notebook_Tab::Recipes&&m_recipe_page>0)--m_recipe_page;
            if(m_notebook_tab==Notebook_Tab::Advancements&&m_advancement_page>0)--m_advancement_page;
            return;
        case A::Notebook_Next:
            if(m_notebook_tab==Notebook_Tab::Recipes&&m_recipe_page+1<m_recipe_matches.size())++m_recipe_page;
            if(m_notebook_tab==Notebook_Tab::Advancements&&m_advancement_page+1<Advancements::visible_ids.size())++m_advancement_page;
            return;
        case A::Clear_Query: m_recipe_query.clear();refresh_recipe_matches();return;
        case A::Arrange:
            if(!arrange_notebook_recipe()){
                m_crypt_menu_error=true;
                m_crypt_menu_feedback=tr(m_workbench_recipe_book?"notebook.workbench_blocked":"notebook.arrange_failed");
                if(m_workbench_recipe_book&&std::getenv("OPTICRAFT_CMDFILE"))
                    LOG_INFO("[Recipe book] Workbench arrangement refused");
            }
            return;
        case A::Prev: if(m_crypt_atlas_entry>1)--m_crypt_atlas_entry;return;
        case A::Next: if(m_crypt_atlas_entry<m_expedition.entries().size())++m_crypt_atlas_entry;return;
        case A::Abandon: m_crypt_confirm=true;return;
        case A::Cancel: m_crypt_confirm=false;return;
        default: break;
    }
    const bool atlas=action==A::Atlas_Mark;
    const char* sub=action==A::Start?"start":action==A::Report?"report":
                    action==A::Confirm?"abandon":"mark";
    if(action==A::Confirm)m_crypt_confirm=false;
    std::string result;
    const bool ok=atlas?expedition_command(sub,m_crypt_atlas_entry,result):crypt_command(sub,result);
    m_crypt_menu_error=!ok;
    m_crypt_menu_feedback=ok&&action==A::Start?tr("crypt.searching"):
        ok&&(action==A::Mark||atlas)?tr("crypt.mark_set"):
        ok&&action==A::Confirm?tr("crypt.cancelled"):result;
    if(std::getenv("OPTICRAFT_CMDFILE"))
        LOG_INFO(std::string("[expedition-ui] ")+(atlas?"atlas ":"")+sub+(ok?" -> ok: ":" -> failed: ")+result);
}

void Game::capture_crypt_tracker(Game_Frame_View& frame,glm::vec3 feet) const {
    if(m_spectator)return;
    if(m_crypt_search) {
        if(m_world_session.settings().dimension=="overworld")
            frame.crypt_tracker=Crypt_Tracker{"Finding a crypt","Bring 3 torches and a pickaxe",0,false};
        return;
    }
    if(const auto& a=m_crypts.active()) {
        const auto o=crypt_objective(*a);
        if(m_world_session.settings().dimension!="overworld") {
            frame.crypt_tracker=Crypt_Tracker{"Signal Crypts","Return to the Overworld",a->lit,a->sealed};
            return;
        }
        const auto p=crypt_feet(feet);
        if(!p)return;
        const auto horizontal=int(std::hypot(double(o.point[0])-(*p)[0],double(o.point[2])-(*p)[2]));
        std::string detail=horizontal<=5&&std::abs(o.point[1]-(*p)[1])<=1?o.hint:
            crypt_xyz(o.point)+" | "+std::to_string(horizontal)+"m";
        frame.crypt_tracker=Crypt_Tracker{o.title,std::move(detail),a->lit,a->sealed};
    }
}

void Game::tick_crypt_expedition() {
    if(m_tick.current_tick()%5||(!m_crypt_search&&!m_crypts.active())||!m_player_ptr||!m_chunk_manager_ptr||
       m_world_session.transition().pending()||m_world_session.settings().dimension!="overworld"||
       m_spectator||!m_player_ptr->is_alive())return;
    const auto p=crypt_feet(m_player_ptr->get_position());
    if(!p)return;
    if(auto& search=m_crypt_search;search) {
        // At most one cached worldgen plan per slice. No waiting for residency,
        // I/O, locking the whole chunk cache or forcing any chunk to generate.
        const auto cell=search->cells[search->next++];
        if(const auto plan=m_world_generator->expedition_dungeon(cell[0],cell[1]);plan){
            Crypt_Expeditions::Route route;
            route.site=cell;route.camp=search->camp;
            const auto world=[&](const Dungeon_Block& b){return Crypt_Point{plan->x+b.x,plan->y+b.y,plan->z+b.z};};
            for(unsigned i=0;i<3;++i)route.stations[i]=world(plan->layout.signal_stations[i]);
            route.spawner=world(plan->layout.spawner);
            if(!Crypt_Expeditions::near(route.camp,route.stations[0],80,512)&&
               m_crypts.start(route,search->survival&&m_game_mode==Game_Mode::Survival)) {
                search.reset();++m_crypt_menu_revision;
                if(m_crypt_menu){m_crypt_menu_feedback=tr("crypt.route_ready");m_crypt_menu_error=false;}
                push_chat_message("Crypt expedition: follow the tracker to the Vestibule. Bring 3 torches and a pickaxe.");
                return;
            }
        }
        if(search->next==search->cells.size()){
            search.reset();++m_crypt_menu_revision;
            if(m_crypt_menu){m_crypt_menu_feedback=tr("crypt.no_site");m_crypt_menu_error=true;}
            push_chat_message("No unsurveyed crypt found within range. Travel farther and try /expedition start.");
        }
        return;
    }
    if(m_game_mode!=Game_Mode::Survival)m_crypts.use_creative();
    const auto& run=*m_crypts.active();
    if(run.sealed)return;
    const auto read=[&](Crypt_Point b)->std::optional<Block_Types>{
        auto c=m_chunk_manager_ptr->get_chunk_coords_for_world(b[0],b[1],b[2]);
        if(!m_chunk_manager_ptr->is_chunk_loaded(c.x,c.y,c.z))return {};
        return m_chunk_manager_ptr->get_block_world(b[0],b[1],b[2]);
    };
    for(unsigned i=0;i<3;++i){
        const auto station=run.route.stations[i];
        if((run.lit&(1u<<i))||!Crypt_Expeditions::near(*p,station,3,1))continue;
        if(m_crypts.light(i,*p,read(station)==Block_Types::Torch)){
            ++m_crypt_menu_revision;
            push_chat_message(std::string(Crypt_Expeditions::station_names[i])+" restored. "+
                std::to_string(std::popcount(run.lit))+"/3 signals.");
            m_audio.play(Audio::Sound::Crystal,glm::vec3(station[0],station[1],station[2]),.7f,3);
        }
    }
    if(run.lit==7&&Crypt_Expeditions::near(*p,run.route.spawner,4,1)){
        const auto b=read(run.route.spawner);
        if(m_crypts.seal(*p,b.has_value()&&*b!=Block_Types::Dungeon_Spawner)){
            ++m_crypt_menu_revision;
            push_chat_message("Crypt secured. Return to camp and turn in the expedition with F6.");
        }
    }
}

bool Game::crypt_command(std::string_view sub,std::string& reply) {
    using namespace Crypt_Expeditions;
    if(sub!="status")++m_crypt_menu_revision;
    if(!m_crypts.available()){reply="Crypt ledger is unreadable. The saved file was left unchanged.";return false;}
    if(sub=="status"){
        if(m_crypt_search){reply="Searching for an unsurveyed crypt...";return true;}
        if(const auto& a=m_crypts.active()){
            const auto o=crypt_objective(*a);
            reply="Crypt expedition | "+std::to_string(std::popcount(a->lit))+"/3 signals\n"+
                o.title+std::string(" at ")+crypt_xyz(o.point)+"\n"+o.hint+
                "\nCamp: "+crypt_xyz(a->route.camp);
            return true;
        }
        reply="Signal Crypts | Completed: "+std::to_string(m_crypts.completed())+
            "\n/expedition start - set up camp and search for a crypt.";
        return true;
    }
    if(sub=="abandon"){
        const bool pending=m_crypt_search.has_value();
        m_crypt_search.reset();
        if(!m_crypts.abandon()&&!pending){reply="No active expedition.";return false;}
        reply="Expedition abandoned. Your world and placed blocks were not changed.";return true;
    }
    if(!m_player_ptr||!m_world_generator||!m_chunk_manager_ptr||m_world_session.settings().dimension!="overworld"||
       m_world_session.transition().pending()||m_spectator||!m_player_ptr->is_alive()){
        reply="In the Overworld, as a living non-spectator player only.";return false;
    }
    const auto p=crypt_feet(m_player_ptr->get_position());
    if(!p){reply="Outside expedition coordinate range.";return false;}
    if(sub=="start"){
        if(m_crypt_search||m_crypts.active()){reply="An expedition is underway. Use /expedition status.";return false;}
        if(m_crypts.exhausted()){reply="The crypt ledger is full.";return false;}
        if(!m_player_ptr->is_on_ground()||m_mobs.is_riding()){
            reply="Stand on solid ground before making camp.";return false;
        }
        auto c=m_chunk_manager_ptr->get_chunk_coords_for_world((*p)[0],(*p)[1],(*p)[2]);
        if(!m_chunk_manager_ptr->is_chunk_loaded(c.x,c.y,c.z)){
            reply="Wait for the camp's terrain to load first.";return false;
        }
        const int x=(*p)[0],z=(*p)[2];
        const auto dim=get_dimension_info(m_world_generator->get_dimension_id());
        if(dim.terrain!=Terrain_Mode::Noise){reply="Crypts are not available in this generation mode.";return false;}
        Crypt_Search search;
        search.camp=*p;search.survival=m_game_mode==Game_Mode::Survival;
        constexpr int cell_size=Dungeon_Regions::cell_size;
        const int cx=Dungeon_Regions::floor_div(x,cell_size),cz=Dungeon_Regions::floor_div(z,cell_size);
        std::vector<std::pair<int64_t,Site>> ranked;
        const auto seed=static_cast<uint32_t>(m_world_session.settings().seed);
        for(int dz=-3;dz<=3;++dz)for(int dx=-3;dx<=3;++dx){
            const Site cell{cx+dx,cz+dz};
            if(m_crypts.surveyed(cell)||Dungeon_Regions::region_hash(seed,cell[0],cell[1],0xD0D07Eull)%100u>=42u)continue;
            const auto [tx,tz]=Dungeon_Regions::centre(seed,cell[0],cell[1]);
            const int64_t vx=int64_t(tx)-x,vz=int64_t(tz)-z;
            const auto d=vx*vx+vz*vz;
            if(d>=88*88&&d<=900*900)ranked.emplace_back(d,cell);
        }
        std::sort(ranked.begin(),ranked.end());
        for(const auto& e:ranked)search.cells.push_back(e.second);
        if(search.cells.empty()){reply="No unvisited crypt in range. Make camp farther away.";return false;}
        m_crypt_search=std::move(search);
        reply="Camp set. Searching for a crypt. Bring 3 torches and a pickaxe.";return true;
    }
    if(!m_crypts.active()){reply="No active expedition. Use /expedition start.";return false;}
    if(sub=="report"){
        if(m_game_mode!=Game_Mode::Survival)m_crypts.use_creative();
        const auto xp=m_crypts.report(*p);
        if(!xp){reply="Restore all signals, clear the spawner and return within 10 blocks of camp.";return false;}
        if(*xp>0){m_inventory_ptr->add_xp(*xp);award_advancement(Advancements::Id::Crypt);}
        reply="Expedition complete. Surveyed crypts: "+std::to_string(m_crypts.completed())+
             (*xp>0?" | +"+std::to_string(*xp)+" XP":" | practice route, no XP");
        return true;
    }
    if(sub=="mark"){
        const auto& a=*m_crypts.active();
        const auto o=crypt_objective(a);
        const auto name=std::string("Crypt ")+std::to_string(a.route.site[0])+":"+
            std::to_string(a.route.site[1])+" "+o.title;
        const glm::vec3 pos(o.point[0]+.5f,o.point[1],o.point[2]+.5f);
        auto& map=minimap_for_commands();
        if(const auto* old=map.find_named(name)){
            if(old->pos!=pos){reply="Waypoint name already in use.";return false;}
            reply="Waypoint already marked: "+name;return true;
        }
        if(!map.add_named(pos,name)){reply="Could not add crypt waypoint.";return false;}
        reply="Waypoint added: "+name;return true;
    }
    return false;
}
