#include "world/crafting/Mushroom_Blocks.h"
#include "world/enchanting/Silk_Mining.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool ok,const char* reason){if(!ok)throw std::runtime_error(reason);}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    Item_Stack axe{static_cast<B>(88),1};axe.enchant_silk_touch=1;
    Item_Stack pick{static_cast<B>(82),1};pick.enchant_silk_touch=1;
    Dropped_Item_Manager silk,ordinary;
    for(auto b:{Mushroom_Growth::stem,Mushroom_Growth::red_cap,Mushroom_Growth::brown_cap}){
        ck(Silk_Mining::captures(b,0,axe,true)&&!Silk_Mining::captures(b,0,pick,true),"actual axe not pick");
        std::function<void()> publish;
        ck(silk.prepare_player_drops({8,8,8},b,true,0,{},publish,true),"silk prepare");
        publish();publish();
        for(int i=0;i<200;++i){std::function<void()> p;ck(ordinary.prepare_player_drops({i,8,8},b,true,0,{},p,false),"normal prepare");p();}
    }
    ck(silk.get_items().size()==3,"exact one each");
    for(auto& d:silk.get_items())ck(Mushroom_Growth::large(d.stack.type)&&d.stack.count==1,"full blocks only");
    int red=0,brown=0;
    for(auto& d:ordinary.get_items()){
        ck(d.stack.type==B::Mushroom||d.stack.type==B::Brown_Mushroom,"only small mushrooms, stem no loot");
        if(d.stack.type==B::Mushroom)red+=d.stack.count;else brown+=d.stack.count;
    }
    ck(red>=20&&red<=155&&brown>=20&&brown<=155,"ordinary caps produce rare fungus");
    const auto soil=Mushroom_Growth::mycelium;
    const auto& props=get_block_props(soil);
    ck(props.is_solid&&props.is_opaque&&props.shape==Block_Shape::None&&props.drop_id==int(B::Dirt),"true soil registry");
    Item_Stack shovel{static_cast<B>(89),1};shovel.enchant_silk_touch=1;
    ck(Silk_Mining::captures(soil,0,shovel,true)&&!Silk_Mining::captures(soil,0,axe,true),"mycelium silk shovel only");
    Dropped_Item_Manager soil_silk,soil_dirt;
    for(auto entry:{std::pair{&soil_silk,true},std::pair{&soil_dirt,false}}){
        std::function<void()> p;ck(entry.first->prepare_player_drops({0,8,0},soil,true,0,{},p,entry.second),"soil harvest prepare");p();p();
        ck(entry.first->get_items().size()==1&&entry.first->get_items()[0].stack.count==1&&
           entry.first->get_items()[0].stack.type==(entry.second?soil:B::Dirt),"one exact soil or dirt");
    }
    ck(Silk_Mining::captures(Soil_Blocks::podzol,0,shovel,true),"podzol silk shovel");
    ck(get_block_props(Soil_Blocks::podzol).drop_id==int(B::Dirt),"podzol ordinary dirt");
    std::cout<<"PASS 3 exact silk blocks, ordinary small mushrooms red="<<red<<" brown="<<brown<<", stem no ordinary loot\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
