#include "mobs/Mob.h"
#include "mobs/Mob_Armor_Texture.h"
#include <set>
#include "world/blocks/Chainmail_Armor.h"
#include "entities/hostile/Hostile_Mob.h"
#include "rendering/vulkan/entities/EntityBatchPlan.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <iostream>
#include <stdexcept>
#include <cmath>
using namespace OptiCraft::Vulkan;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
static void near(float a,float b){ck(std::abs(a-b)<1.e-5f,"pose mismatch");}
int main()try{
    Mob mob;ck(mob.load("assets/mobs/zombie_voxel.glb"),"real zombie model");mob.set_anthropomorphic(true);mob.play_animation("Walk");mob.seek_animation(.31f);
    Shader s;glm::mat4 identity(1);mob.set_position({18,6,-7});mob.set_yaw_degrees(81);mob.set_roll_degrees(20);mob.set_scale(1.25f);
    auto capture=[&]{
        EntityDraw body;
        {Mob::EntitySink sink=[&](EntityDraw&& d){body=std::move(d);};Mob::ScopedEntitySink scoped(sink);mob.render(s,identity,identity,.63f);}
        return body;
    };
    auto empty=capture();unsigned count=0;Mob::emit_vulkan_armor(empty,[&](EntityDraw&&){++count;});ck(count==0,"no gear means no attachments");
    mob.equip(Mob_Equipment_Slot::MainHand,{Block_Types::Bow,1});auto bowOnly=capture();Mob::emit_vulkan_armor(bowOnly,[&](EntityDraw&&){++count;});ck(count==0,"held bow alone is not armor");
    std::vector<EntityDraw> pieces;
    const std::array<unsigned,4> bases{144,152,102,148};
    const unsigned all[]={bases[0],bases[1],bases[2],bases[3],Chainmail_Armor::first};
    std::array<std::shared_ptr<const EntityAsset>,5> seen;
    for(unsigned k=0;k<5;++k){
        for(unsigned i=0;i<4;++i)ck(mob.equip(Mob_Equipment_Slot(unsigned(Mob_Equipment_Slot::Helmet)+i),{Block_Types(all[k]+i),1}),"equip");
        auto body=capture();Mob::GL_Draw gl;
        {Mob::GL_Entity_Sink sink=[&](Mob::GL_Draw&& d){gl=std::move(d);};Mob::Scoped_GL_Entity_Sink scoped(sink);mob.render(s,identity,identity,.63f);}
        for(size_t i=0;i<5;++i){
            ck(body.armor[i].type==uint16_t(gl.armor[i].type)&&body.armor[i].joint==gl.armor[i].joint&&body.armor[i].shape==gl.armor[i].shape,"GL and VK equipment slots equal");
            for(int j=0;j<3;++j){near(body.armor[i].center[j],gl.armor[i].center[j]);near(body.armor[i].size[j],gl.armor[i].size[j]);}
        }
        body.motion.matched=true;body.motion.previous_offset={-8,0,4};body.pose.options={body.pose.options[0],.43f,.23f,241};
        Mob::interpolate_vulkan_draw(body,.5f);
        pieces.clear();Mob::emit_vulkan_armor(body,[&](EntityDraw&& d){pieces.push_back(std::move(d));});
        ck(pieces.size()==8,"head/body/two shoulders/two leggings/two boots");
        const auto root=glm::make_mat4(body.pose.model.data());
        for(size_t i=0;i<pieces.size();++i){
            const auto& p=pieces[i];const auto& b=body.armor[i];
            ck(b.joint>=0&&b.joint<6,"actual bone attachment");
            ck(p.asset->indices.size()==(b.shape?30u:36u),"reusable shape geometry");
            const auto joint=root*glm::make_mat4(body.pose.bones[size_t(b.joint)].data());
            const auto model=glm::scale(glm::translate(joint,gl.armor[i].center),gl.armor[i].size);
            if(b.shape){
                ck(b.size[0]<.75f,"helmet fitted to skull, not arm span");
                for(const auto& v:p.asset->vertices)if(v.normal[2]==1.f)ck(v.position[1]>=.299f,"open front below brow");
            }
            for(int j=0;j<16;++j)near(p.pose.model[j],glm::value_ptr(model)[j]);
            ck(p.pose.options[0]==0&&p.pose.options[1]==.43f&&p.pose.options[2]==.23f&&p.pose.options[3]==241,"unskinned child retains light and hurt flash");
            ck(!p.animation&&!p.previous_animation&&!p.motion.id,"no independent animation/identity");
        }
        seen[k]=pieces[0].asset;
        auto plan=EntityBatchPlan::build(pieces);
        ck(plan.runs.size()==2&&plan.poses.size()==8,"shell and cube batched by material and shape");
        const auto& t=pieces[0].asset->textures[0];
        if(k==4){
            ck(t.width==16&&t.height==16&&t.rgba.size()==1024,"woven texture");
            unsigned holes=0;for(size_t j=3;j<t.rgba.size();j+=4)holes+=t.rgba[j]==0;ck(holes>0&&holes<256,"alpha weave");
        }else{
            ck(t.width==16&&t.height==16&&t.rgba.size()==1024,"pixel armor texture");
            const auto expected=Mob_Armor_Texture::tile(k);
            ck(std::equal(t.rgba.begin(),t.rgba.end(),expected.begin()),"exact common GL/VK tile");
            std::set<std::array<uint8_t,3>> colors;
            for(size_t i=0;i<t.rgba.size();i+=4){ck(t.rgba[i+3]==255,"opaque material");colors.insert({t.rgba[i],t.rgba[i+1],t.rgba[i+2]});}
            ck(colors.size()>5,"real pixel variation");
        }
        unsigned repeat=0;Mob::emit_vulkan_armor(body,[&](EntityDraw&& p){ck(p.asset==pieces[repeat].asset,"immutable asset reused");++repeat;});ck(repeat==8,"repeat draws");
    }
    for(size_t i=0;i<seen.size();++i)for(size_t j=0;j<i;++j)ck(seen[i]!=seen[j],"distinct materials");
    auto walking=capture();mob.seek_animation(.79f);auto walking2=capture();
    std::vector<EntityDraw> a,b;Mob::emit_vulkan_armor(walking,[&](EntityDraw&& d){a.push_back(std::move(d));});Mob::emit_vulkan_armor(walking2,[&](EntityDraw&& d){b.push_back(std::move(d));});
    ck(a.size()==8&&b.size()==8,"animated equipment");bool moves=false;
    for(size_t i=0;i<a.size();++i)if(a[i].pose.model!=b[i].pose.model)moves=true;
    ck(moves,"armor follows changing actual skeleton pose");
    Mob skeleton;ck(skeleton.load("assets/mobs/skeleton_archer.glb"),"real skeleton");skeleton.set_anthropomorphic(true);
    for(unsigned i=0;i<4;++i)skeleton.equip(Mob_Equipment_Slot(unsigned(Mob_Equipment_Slot::Helmet)+i),{Block_Types(Chainmail_Armor::first+i),1});
    EntityDraw sk;{Mob::EntitySink sink=[&](EntityDraw&& d){sk=std::move(d);};Mob::ScopedEntitySink scoped(sink);skeleton.render(s,identity,identity,.63f);}
    unsigned groups=0;bool skull=false,shin=false;for(const auto& box:sk.armor)if(box.type){ck(box.joint>=0,"skeleton fitted regions");groups++;skull|=box.shape==1;shin|=box.joint==skeleton.bone_index("Shin_L")||box.joint==skeleton.bone_index("Shin_R");}
    ck(groups>=8&&skull&&shin,"skeleton limb/skull gear");
    // Every RGB instance uses one neutral immutable material, but distinct
    // per-instance tint data survives capture and the shared batch planner.
    std::array<uint32_t,4> colors{0x01ce251fu,0x012b63efu,0x01b7ce1fu,0x01000000u};
    for(unsigned i=0;i<4;++i){
        Item_Stack dyed{Block_Types(144+i),1};dyed.leather_color=colors[i];
        ck(mob.equip(Mob_Equipment_Slot(unsigned(Mob_Equipment_Slot::Helmet)+i),dyed),"equip dyed");
    }
    auto colored=capture();Mob::GL_Draw coloredGL;
    {Mob::GL_Entity_Sink sink=[&](Mob::GL_Draw&& d){coloredGL=std::move(d);};Mob::Scoped_GL_Entity_Sink scoped(sink);mob.render(s,identity,identity,.63f);}
    std::vector<EntityDraw> pigmentDraws;Mob::emit_vulkan_armor(colored,[&](EntityDraw&& p){pigmentDraws.push_back(std::move(p));});
    ck(pigmentDraws.size()==8,"dyed armor follows eight regions");
    const auto neutral=Mob_Armor_Texture::tile(6);std::set<uint8_t> shades;
    for(size_t j=0;j<neutral.size();j+=4){ck(neutral[j]==neutral[j+1]&&neutral[j]==neutral[j+2]&&neutral[j+3]==255,"neutral textured shading");shades.insert(neutral[j]);}
    ck(shades.size()>5,"texture detail retained");
    for(size_t i=0;i<pigmentDraws.size();++i){
        const auto& bx=colored.armor[i];const auto& p=pigmentDraws[i];
        const auto color=colors[bx.type-144];ck(bx.leather_color==color&&coloredGL.armor[i].leather_color==color,"same immutable GL/VK color");
        near(p.pose.material_tint[0],(16.f+float((color>>16)&255u))/271.f);
        near(p.pose.material_tint[1],(16.f+float((color>>8)&255u))/271.f);
        near(p.pose.material_tint[2],(16.f+float(color&255u))/271.f);
        ck(std::equal(p.asset->textures[0].rgba.begin(),p.asset->textures[0].rgba.end(),neutral.begin()),"shared neutral material");
    }
    auto mixed=EntityBatchPlan::build(pigmentDraws);ck(mixed.runs.size()==2&&mixed.poses.size()==8,"different colors remain batched by shape");
    std::set<std::array<float,4>> batchColors;for(const auto& p:mixed.poses)batchColors.insert(p.material_tint);ck(batchColors.size()==4,"four distinct colors in shared shape batches");
    std::cout<<"PASS 8 dyed bone-bound pieces, shared neutral material, exact RGB both captures, two instanced groups.\n";
    mob.set_anthropomorphic(false);auto unarmored=capture();Mob::emit_vulkan_armor(unarmored,[&](EntityDraw&&){++count;});ck(count==0,"non-anthropomorphic no gear");
    std::cout<<"PASS five materials, 40 fitted zombie regions, actual walking bone motion and skeleton shin/skull gear, GL/VK bounds, alpha, instancing.\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
