// Link against the current game build with tools/link_mesh_fixture.py.
// Run in the build directory (assets/); uses in-memory disposable village rows.
#include "mobs/village/Village_System.h"
#include "entities/player/Inventory.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "utils/text/Localization.h"
#include <sstream>
#include <iomanip>
#include <stdexcept>
#include <iostream>

using B=Block_Types;
using R=Village_System::Mask_Result;
static void ck(bool v,const char* message){if(!v)throw std::runtime_error(message);}
static unsigned state(const Village_System& owner,uint64_t wanted){
    std::istringstream in(owner.serialize());std::string line;
    std::getline(in,line);ck(line.starts_with("VILLAGE_1 "),"village format");
    while(std::getline(in,line)){
        std::istringstream r(line);std::string tag,fx;uint64_t id=0;float v=0;
        if(!(r>>tag>>id)||tag!="G"||id!=wanted)continue;
        for(int i=0;i<7;++i)ck(bool(r>>v),"position/home/HP tuple");
        ck(bool(r>>std::quoted(fx)),"effects snapshot");
        unsigned built=0;
        r>>std::ws;if(!r.eof())ck(bool(r>>built),"construction suffix");
        return built;
    }
    throw std::runtime_error("guardian absent");
}
static void aim(Village_System& owner,float x,float y=8.f){
    for(float height:{1.4f,1.1f,.7f}){
        if(owner.aim({x,y+height,10.75f},{0.f,0.f,-1.f},4.f)>=0.f)return;
    }
    throw std::runtime_error("guardian not reached by actual model ray");
}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"block atlas");
    const std::string legacy="VILLAGE_1 100\n"
        "G 41 8.5 8 8.5 8.5 8 8.5 4 \"\" 2\n"
        "G 42 14.5 8 8.5 14.5 8 8.5 100 \"\" 1\n"
        "G 43 20.5 8 8.5 20.5 8 8.5 4 \"\" 3\n"
        "G 44 26.5 8 8.5 26.5 8 8.5 4 \"\" 2\n";
    Village_System owner;owner.deserialize(legacy);
    ck(owner.golem_count()==4&&state(owner,41)==2&&state(owner,43)==3,"mixed legacy/masked/unmasked/iron restore");
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    auto* hand=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
    Dropped_Item_Manager drops;std::string feedback;
    aim(owner,8.5f);
    *hand={B::Stone,1};
    ck(owner.use_snow_guardian_shears(inv,true,drops,feedback)==R::No_Target,"wrong tool");
    *hand={B::Shears,1};
    const int limit=effective_max_durability(*hand);ck(limit>1,"actual shear durability");
    hand->damage=limit;
    ck(owner.use_snow_guardian_shears(inv,true,drops,feedback)==R::Handled&&state(owner,41)==2&&drops.get_items().empty(),
       "invalid tool does not remove mask or spawn loot");
    hand->damage=0;
    ck(owner.use_snow_guardian_shears(inv,true,drops,feedback)==R::Removed&&feedback=="Snow Guardian mask removed.","actual mask removed and English localized");
    ck(state(owner,41)==3&&hand->damage==1&&drops.get_items().size()==1&&
       drops.get_items()[0].stack.type==B::Carved_Pumpkin&&drops.get_items()[0].stack.count==1,"one mask, one wear, saved state");
    aim(owner,8.5f);
    ck(owner.use_snow_guardian_shears(inv,true,drops,feedback)==R::Handled&&hand->damage==1&&drops.get_items().size()==1,
       "no repeat drop or wear");
    aim(owner,14.5f);
    ck(owner.use_snow_guardian_shears(inv,true,drops,feedback)==R::No_Target&&state(owner,42)==1,"iron actor untouched");
    aim(owner,20.5f);
    ck(owner.use_snow_guardian_shears(inv,true,drops,feedback)==R::Handled&&state(owner,43)==3&&drops.get_items().size()==1,
       "restored unmasked actor can't drop another mask");
    const auto encoded=owner.serialize();Village_System reopened;reopened.deserialize(encoded);
    ck(reopened.golem_count()==4&&state(reopened,41)==3&&state(reopened,42)==1&&state(reopened,44)==2,"actual save/reopen");
    aim(reopened,8.5f);
    ck(reopened.use_snow_guardian_shears(inv,true,drops,feedback)==R::Handled&&drops.get_items().size()==1,
       "reload doesn't duplicate mask");
    aim(reopened,26.5f);hand->damage=limit-1;
    ck(reopened.use_snow_guardian_shears(inv,true,drops,feedback)==R::Broke_Tool&&hand->is_empty()&&
       state(reopened,44)==3&&drops.get_items().size()==2,"last durability still delivers exactly one mask");
    Village_System creative;creative.deserialize("VILLAGE_1 100\nG 45 8.5 8 8.5 8.5 8 8.5 4 \"\" 2\n");
    ck(Localization::get().set_language("ru"),"Russian localization");
    inv.set_mode(Game_Mode::Creative);*hand={B::Shears,1};aim(creative,8.5f);
    ck(creative.use_snow_guardian_shears(inv,false,drops,feedback)==R::Removed&&hand->damage==0&&
       state(creative,45)==3&&drops.get_items().size()==3&&feedback=="Маска снежного стража снята.","creative mask has no wear and Russian localized");
    Village_System dispenser;dispenser.deserialize(legacy);Dropped_Item_Manager physical;
    using D=Village_System::Dispenser_Mask_Result;
    Item_Stack tool{B::Shears,1};
    ck(dispenser.shear_snow_guardian_at_dispenser({14,8,8},tool,physical)==D::No_Target&&tool.damage==0,"iron dispenser control");
    ck(dispenser.shear_snow_guardian_at_dispenser({20,8,8},tool,physical)==D::No_Target&&tool.damage==0,"unmasked dispenser control");
    ck(dispenser.shear_snow_guardian_at_dispenser({8,8,8},tool,physical)==D::Applied&&tool.damage==1&&state(dispenser,41)==3,"one real mask and wear");
    ck(dispenser.shear_snow_guardian_at_dispenser({8,8,8},tool,physical)==D::No_Target&&tool.damage==1&&physical.get_items().size()==1,"no repeat");
    tool.damage=effective_max_durability(tool)-1;
    ck(dispenser.shear_snow_guardian_at_dispenser({26,8,8},tool,physical)==D::Applied&&tool.is_empty()&&state(dispenser,44)==3&&physical.get_items().size()==2,"last durability still publishes");
    std::cout<<"PASS automatic mask owner, iron and duplicate controls, tool break and exact drop.\n";
    std::cout<<"PASS production owner: model ray, one worn shears, one carved mask, current state, repeated click, iron exclusion, save/reopen, last-durability break and creative behavior\n";
    return 0;
}catch(const std::exception& ex){std::cerr<<"FAIL "<<ex.what()<<"\n";return 1;}
