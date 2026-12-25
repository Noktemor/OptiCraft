#include "utils/configs/Config_Player.h"
#include "entities/player/Poisonous_Potato.h"
#include "entities/player/Player.h"
#include "entities/items/Dropped_Item.h"
#include "world/crafting/Crop_Manager.h"
#include "core/game/Hud_Item_Slot.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "utils/text/Localization.h"
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool ok,const char* reason){if(!ok)throw std::runtime_error(reason);}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto& props=get_block_props(Poisonous_Potato::item);
    ck(props.name=="Poisonous Potato"&&props.is_item&&props.food_points==2&&std::abs(props.food_saturation-1.2f)<.001f,"real food properties");
    glm::vec4 rect;ck(Atlas_Registry::get_instance().get_atlas("blocks_main")->get_sprite_pixel_rect("oc_poisonous_potato",rect),"actual sprite");
    ck(Localization::get().set_language("ru")&&make_hud_slot({Poisonous_Potato::item,1}).name=="Ядовитый картофель","Russian");
    ck(Localization::get().set_language("en")&&make_hud_slot({Poisonous_Potato::item,1}).name=="Poisonous Potato","English");
    ck(!Crop_Manager::seed_kind(Poisonous_Potato::item),"not plantable");
    int exact_bonus=0,exact_poison=0;
    for(int i=0;i<100;++i){exact_bonus+=Poisonous_Potato::bonus(true,i);exact_poison+=Poisonous_Potato::poisons(i);ck(!Poisonous_Potato::bonus(false,i),"immature rule");}
    ck(exact_bonus==2&&exact_poison==60,"exhaustive roll boundaries");
    Dropped_Item_Manager drops;
    for(int i=0;i<500;++i){std::function<void()> publish;ck(drops.prepare_player_drops({i,8,8},B::Potato_Crop_1,true,0,{},publish),"immature stage");publish();}
    auto count=[&]{int n=0;for(auto& d:drops.get_items())if(d.stack.type==Poisonous_Potato::item)n+=d.stack.count;return n;};
    ck(count()==0,"no poisonous immature drop");
    for(int i=0;i<2000;++i){std::function<void()> publish;ck(drops.prepare_player_drops({i,9,8},B::Potato_Crop_3,true,i%4,{},publish),"mature stage");publish();publish();}
    int bonus=count();ck(bonus>=10&&bonus<=85,"rare actual bonus loot; no duplicated publisher");
    int poisoned=0;
    for(int i=0;i<128;++i){
        Player p;p.set_hunger_enabled(true);ck(!p.eat_item(Poisonous_Potato::item,2,1.2f),"full hunger refuses");
        p.add_exhaustion((p.get_saturation()+10.f)*Config::hunger_exhaustion_threshold);p.update_hunger(.01f);
        int hp=p.get_food_level();ck(p.eat_item(Poisonous_Potato::item,2,1.2f)&&p.get_food_level()==hp+2,"food consumed");
        poisoned+=p.effects().has(Status_Effect::Poison);
    }
    ck(poisoned>=45&&poisoned<=108,"actual poison chance");
    std::cout<<"PASS actual food, labels, exhaustive probabilities, immature0, mature bonus="<<bonus<<"/2000, poisoned="<<poisoned<<"/128\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
