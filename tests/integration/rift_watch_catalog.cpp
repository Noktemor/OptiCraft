#include "mobs/Mob.h"
#include "world/crafting/Recipe.h"
#include "world/blocks/Container_Session.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "utils/text/Localization.h"
#include <stdexcept>
#include <iostream>
#include <cstdint>
static void check(bool p,const char* m){if(!p)throw std::runtime_error(m);}
int main(){
 using B=Block_Types;
 constexpr B sigil=B(1260),core=B(1261);
 check(Atlas_Registry::get_instance().load_all("assets/atlases",false)==2,"atlas");
 check(Block_Registry::get_instance().get_block_id("Rift Watch Sigil")==1260,"sigil ID");
 check(Block_Registry::get_instance().get_block_id("Rift Watch Core")==1261,"core ID");
 const auto& a=get_block_props(sigil); const auto& b=get_block_props(core);
 check(a.is_item&&b.is_item&&!a.is_solid&&!b.is_solid&&a.uv_top!=b.uv_top,"distinct item UVs");
 check(Localization::get().set_language("ru")&&tr("block.rift_watch_core")=="Сердце Дозора","Russian");check(tr("boss.rift_watch")=="Дозорник Разлома","Russian boss HUD");
 check(Localization::get().set_language("en")&&tr("achievement.rift_watch.title")=="Silence the Rift Watch","English");check(tr("boss.rift_watch")=="Rift Watch","English boss HUD");
 const std::array<B,9> types{B::Air,B::Iron_Ingot,B::Air,B::End_Stone_Bricks,B::Quartz_Crystal,B::End_Stone_Bricks,B::End_Stone_Bricks,B::Air,B::End_Stone_Bricks};
 std::array<Item_Stack,9> grid{};
 for(size_t i=0;i<9;i++)if(types[i]!=B::Air)grid[i]={types[i],1};
 auto& rules=Recipe_Registry::get_instance();
 const auto* recipe=rules.match(grid);
 check(recipe&&recipe->output_type==sigil&&recipe->output_count==1,"recipe");
 auto other=grid;other[4]={B::Rift_Crystal,1}; const auto* wrong=rules.match(other);check(!wrong||wrong->output_type!=sigil,"obsolete Rift Crystal rejected");
 Block_Entity t;t.type=Block_Entity_Type::Crafting_Table;t.slots.assign(grid.begin(),grid.end());
 Container_Session session;Inventory inv;inv.set_mode(Game_Mode::Survival);session.open(t);
 session.click_slot(Container_Session::k_output_slot,inv);
 check(session.peek_crafting_output().is_empty()&&session.close(inv)&&inv.has_resource(sigil,1)&&!inv.has_resource(sigil,2),"one successful exact payment");
 for(const auto& slot:t.slots) check(slot.is_empty(),"all six paid");
 Mob m;check(m.load("assets/mobs/rift_watch.glb"),"native model loader");
 auto model=m.model_asset();
 check(model&&model->get_cpu_indices().size()==1440&&model->get_bones().size()==6,"geometry and joints");
 check(model->has_animation("Idle")&&model->has_animation("Telegraph")&&model->has_animation("Attack"),"clips");
 auto v=model->vulkan_asset();check(bool(v)&&bool(model->visual_rig()),"immutable backend model and rig");
 std::cout<<"Imported Rift Watch ("<<model->get_cpu_vertices().size()<<" verts, 6 joints), valid CPU immutable backend asset. Renderless catalog/crafting passed.\n";
 return 0;
}
