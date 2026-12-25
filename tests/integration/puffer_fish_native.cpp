#include "utils/configs/Config_Player.h"
#include "world/fishing/Fishing_Line.h"
#include "world/crafting/Infusion.h"
#include "entities/player/Player.h"
#include "core/game/Hud_Item_Slot.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "utils/text/Localization.h"
#include <iostream>
#include <stdexcept>
using B=Block_Types;using H=Fishing_Loot::Habitat;
static void ck(bool b,const char* msg){if(!b)throw std::runtime_error(msg);}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto item=Puffer_Fish::item;const auto& p=get_block_props(item);
    ck(p.is_item&&p.food_points==1&&std::abs(p.food_saturation-.2f)<.001f,"registered original fish");
    ck(Localization::get().set_language("ru")&&make_hud_slot({item,1}).name=="Иглобрюх","ru");
    ck(Localization::get().set_language("en")&&make_hud_slot({item,1}).name=="Pufferfish","en");
    unsigned ocean=0;
    for(unsigned v=0;v<20;++v){
        ocean+=Fishing_Loot::select(20,v,true,H::Ocean)==item;
        ck(Fishing_Loot::select(20,v,true,H::Inland)!=item&&Fishing_Loot::select(20,v,true,H::Marsh)!=item,"ocean only");
    }
    ck(ocean==3&&Fish_Food::raw(item),"15 percent ordinary ocean variant, advancement");
    for(int i=0;i<32;++i){
        Player player;player.set_hunger_enabled(true);
        ck(!player.eat_item(item,1,.2f)&&player.effects().empty(),"full hunger refuses");
        player.add_exhaustion((player.get_saturation()+8.f)*Config::hunger_exhaustion_threshold);player.update_hunger(.01f);
        const auto before=player.get_food_level();
        ck(player.eat_item(item,1,.2f)&&player.get_food_level()==before+1,"actual eating");
        ck(player.effects().amplifier(Status_Effect::Poison)==3&&player.effects().amplifier(Status_Effect::Hunger)==2,"always poison IV hunger III");
        for(const auto& slot:player.effects().slots()){
            if(slot.effect==Status_Effect::Poison)ck(slot.remaining==60.f,"poison duration");
            if(slot.effect==Status_Effect::Hunger)ck(slot.remaining==15.f,"hunger duration");
        }
    }
    auto station=Block_Entity::make(Block_Entity_Type::Infusion_Station);
    using namespace Block_Entity_Slots;
    for(auto id:infusion_vessels)station.slots[id]={B::Alchemy_Base,1};
    station.slots[infusion_reagent]={item,1};station.slots[infusion_fuel]={B::Cinder_Salt,1};
    ck(Infusion::reagent(item)&&Infusion::batch_result(B::Alchemy_Base,item)==drink_variant(B::Potion_Breath),"actual table");
    ck(!Infusion::tick(station,.05f),"start brew");
    ck(Infusion::tick(station,20.f),"finish");
    ck(station.slots[infusion_reagent].is_empty(),"one ingredient consumed");
    for(auto id:infusion_vessels)ck(station.slots[id].type==drink_variant(B::Potion_Breath)&&station.slots[id].count==1,"three water breathing potions");
    ck(!Infusion::tick(station,20.f),"cannot repeat without ingredient");
    std::cout<<"PASS 32 actual food trials, 3/20 ocean variants and real transactional three-vessel brew.\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
