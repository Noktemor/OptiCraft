#include "core/game/Hud_Item_Slot.h"
#include "entities/player/Inventory.h"
#include "world/crafting/Leather_Dye.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    const auto* atlas=Atlas_Registry::get_instance().get_atlas("blocks_main");
    unsigned n=0;const char* keys[]={"helmet","chestplate","leggings","boots"};
    for(unsigned i=0;i<4;++i){
        Item_Stack item{B(unsigned(B::Leather_Helmet)+i),1,3};item.custom_name="Named armor";item.enchant_protection=1;
        auto plain=make_hud_slot(item);
        ck(plain.icon_uv==get_block_props(item.type).uv_icon&&plain.icon_tint==glm::vec4(1.f),"plain appearance unchanged");
        std::string key=std::string("oc_leather_neutral_")+keys[i];ck(atlas->has_sprite(key),"neutral atlas sprite");
        for(unsigned d=0;d<16;++d){
            item.leather_color=Leather_Dye::pack(Leather_Dye::palette[d]);auto colored=make_hud_slot(item);
            ck(colored.icon_uv==atlas->get_uv_coords(key)&&colored.icon_uv!=plain.icon_uv,"neutral mask selected");
            const auto rgb=Leather_Dye::palette[d];
            ck(colored.icon_tint==glm::vec4((16.f+rgb[0])/271.f,(16.f+rgb[1])/271.f,(16.f+rgb[2])/271.f,1.f),"precise tint");
            ck(colored.name==plain.name&&colored.durability==plain.durability&&colored.enchanted,"HUD metadata unchanged");++n;
        }
    }
    ck(make_hud_slot({B::Iron_Helmet,1}).icon_tint==glm::vec4(1.f),"other gear unaffected");
    std::cout<<"PASS "<<n<<" neutral icon + tint pairs, original icon, tooltip, durability and ordinary gear retained.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
