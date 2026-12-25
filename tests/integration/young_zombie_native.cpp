#include "entities/hostile/Hostile_Mob.h"
#include "mobs/Wild_Mob_Save.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "mobs/Mob.h"
#include <glm/gtc/type_ptr.hpp>
#include <iostream>
#include <sstream>
#include <cmath>
#include <stdexcept>
using K=Hostile_Kind;
using B=Block_Types;
using namespace OptiCraft::Vulkan;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static bool near(float a,float b){return std::abs(a-b)<1e-4f;}
static EntityDraw vk(Hostile_Mob& m){
    Shader s;glm::mat4 I(1.f);EntityDraw d;
    Mob::EntitySink sink=[&](EntityDraw&& draw){d=std::move(draw);};Mob::ScopedEntitySink guard(sink);
    m.render(s,I,I,1);return d;
}
static Mob::GL_Draw gl(Hostile_Mob& m){
    Shader s;glm::mat4 I(1.f);Mob::GL_Draw d;
    Mob::GL_Entity_Sink sink=[&](Mob::GL_Draw&& draw){d=std::move(draw);};Mob::Scoped_GL_Entity_Sink guard(sink);
    m.render(s,I,I,1);return d;
}
int main()try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    unsigned young=0;for(unsigned i=0;i<2000;++i)young+=Zombie_Variant::tier_for_roll(i)==Zombie_Variant::young;
    ck(young==100,"one in twenty natural choices");
    ck(!Zombie_Variant::is_young(K::Slime,1)&&!Zombie_Variant::is_young(K::Zombie,0),"other tier meanings unchanged");
    Hostile_Mob adult(K::Zombie,"Adult",{0,80,0},2,false),child(K::Zombie,"Young",{0,80,0},1,false);
    ck(adult.load_model()&&child.load_model(),"same real registered voxel model");
    const auto& a=adult.stats();const auto& b=child.stats();
    ck(near(b.height,a.height*.5f)&&near(b.width,a.width*.5f)&&near(b.run_speed,a.run_speed*1.4f)&&b.max_health==a.max_health,"scale, pace and health");
    ck(adult.burns_in_daylight()&&child.burns_in_daylight()&&child.kind()==adult.kind(),"same zombie rules");
    ck(child.get_hitbox_max().y-child.get_hitbox_min().y<adult.get_hitbox_max().y-adult.get_hitbox_min().y,"actual smaller aim box");
    Item_Stack armor{B::Leather_Helmet,1,3};armor.leather_color=0x01dc2727u;
    ck(adult.equip(Mob_Equipment_Slot::Helmet,armor)&&child.equip(Mob_Equipment_Slot::Helmet,armor),"shared dyed armor");
    auto A=vk(adult),C=vk(child);auto AG=gl(adult),CG=gl(child);
    ck(A.asset&&C.asset&&A.asset==C.asset&&AG.model==CG.model,"shared immutable geometry");
    auto ma=glm::make_mat4(A.pose.model.data()),mc=glm::make_mat4(C.pose.model.data());
    ck(near(glm::length(glm::vec3(mc[0])),.5f*glm::length(glm::vec3(ma[0]))),"Vulkan 1/2 model");
    ck(near(glm::length(glm::vec3(CG.transform[0])),.5f*glm::length(glm::vec3(AG.transform[0]))),"GL 1/2 model");
    std::vector<EntityDraw> av,cv;Mob::emit_vulkan_armor(A,[&](EntityDraw&&x){av.push_back(std::move(x));});Mob::emit_vulkan_armor(C,[&](EntityDraw&&x){cv.push_back(std::move(x));});
    ck(!av.empty()&&av.size()==cv.size(),"child gear");
    for(size_t i=0;i<av.size();++i){ck(av[i].asset==cv[i].asset&&av[i].pose.material_tint==cv[i].pose.material_tint,"same colored material");}
    // Existing wild-mob codec already stores the variant tier.
    Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Hostile;r.kind=unsigned(child.kind());r.tier=child.variant_tier();r.hp=child.get_health();r.position=child.get_position();
    Wild_Mob_Save::capture_equipment(r,*child.equipment());std::stringstream stream;stream<<Wild_Mob_Save::magic<<'\n';Wild_Mob_Save::write(stream,r);
    Wild_Mob_Save::Store store;store.load(stream);bool found=false;
    store.each([&](const auto& saved){ck(saved.kind==unsigned(K::Zombie)&&saved.tier==1,"exact age");Mob_Equipment restored;ck(Wild_Mob_Save::restore_equipment(saved,restored)&&restored.get(Mob_Equipment_Slot::Helmet).leather_color==armor.leather_color,"exact saved pigment");found=true;});
    ck(found,"persisted child");
    std::cout<<"PASS 100/2000 young variants, same zombie rules, half-size stats and GL/Vulkan poses, exact saved variant and color.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
