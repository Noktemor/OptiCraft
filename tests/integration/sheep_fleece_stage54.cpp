#ifdef NDEBUG
#undef NDEBUG
#endif
#include "glad/gl.h"
#include "entities/animals/Passive_Animal.h"
#include "mobs/Mobs_Update.h"
#include "rendering/Shader.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <GLFW/glfw3.h>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <thread>

using B=Block_Types;
using namespace Wild_Mob_Save;
Record sheep(float x,float z,const char* name){
    Record r;r.group=Group::Passive;r.kind=1;r.hp=8;r.position={x,8,z};r.custom_name=name;
    return r;
}
Record find(const Mobs_Update& mobs,const char* name){
    std::stringstream saved;mobs.save_wild(saved);Store store;store.load(saved);
    std::optional<Record> r;store.each([&](auto& v){if(v.custom_name==name){assert(!r);r=v;}});
    assert(r);return *r;
}
int count_drop(const Dropped_Item_Manager& drops,B type){
    int count=0;for(const auto& x:drops.get_items())if(x.stack.type==type)count+=x.stack.count;
    return count;
}
int main(int argc,char** argv){
    assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    assert(Sheep_Fleece::inherited(4,14,false)==1&&Sheep_Fleece::inherited(14,4,true)==1);
    assert(Sheep_Fleece::inherited(15,12,true)==12);
    assert(Sheep_Fleece::inherited(13,0,true)==5);
    assert(glfwInit());glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto* window=glfwCreateWindow(96,96,"OptiCraft fleece",nullptr,nullptr);assert(window);
    glfwMakeContextCurrent(window);assert(gladLoadGL((GLADloadfunc)glfwGetProcAddress));
    {
        Shader shader("assets/shaders/mob_vertex.glsl","assets/shaders/mob_fragment.glsl");
        Passive_Animal model(Passive_Kind::Sheep,"Test",{0,0,0});assert(model.load_model());
        std::shared_ptr<const OptiCraft::Vulkan::EntityAsset> white;
        const auto mesh=[&](Passive_Animal& m){
            OptiCraft::Vulkan::EntityDraw d;
            Mob::EntitySink sink=[&](auto&& draw){d=std::move(draw);};
            Mob::ScopedEntitySink collect(sink);
            m.render(shader,glm::mat4(1),glm::mat4(1),1.f);
            assert(d.asset&&d.asset->primitives.size()==2);
            return d;
        };
        white=mesh(model).asset;
        auto base=white->primitives[0].texture,fur=white->primitives[1].texture;
        assert(base!=fur&&white->primitives[1].material=="Sheep_Fur");
        std::vector<std::vector<uint8_t>> swatches;
        for(uint8_t c=1;c<Sheep_Fleece::count;++c){
            const auto dye=B(447+c);const auto wool=Sheep_Fleece::wool(c);
            assert(Sheep_Fleece::dye_color(dye)==c&&!get_block_props(wool).name.empty());
            assert(model.dye_fleece(c)&&!model.dye_fleece(c)&&model.fleece_item()==wool);
            auto rendered=mesh(model);
            assert(rendered.asset->vertices.size()==white->vertices.size()&&rendered.asset->indices==white->indices);
            assert(rendered.asset->textures[base].rgba==white->textures[base].rgba);
            auto pixels=rendered.asset->textures[fur].rgba;
            assert(pixels!=white->textures[fur].rgba&&std::ranges::find(swatches,pixels)==swatches.end());
            swatches.push_back(std::move(pixels));
        }
        model.render(shader,glm::mat4(1),glm::mat4(1),1.f);
        assert(glGetError()==GL_NO_ERROR);
        assert(model.shear()&&mesh(model).hiddenMaterial=="Sheep_Fur");
        assert(!model.dye_fleece(1));
        assert(model.fleece_color()==15);

        const auto folder=std::filesystem::path(argv[1]);std::filesystem::create_directories(folder);
        World_Settings settings;settings.seed=31337;settings.generation_algorithm=6;
        settings.dimension="superflat";const World_File file(folder/"world.json");assert(file.save(settings));
        auto gen=std::make_shared<World_Generator>("Classic",settings.seed,Dimension_Id::Superflat);
        gen->set_generation_algorithm(6);
        Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);
        const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<end){
            w.update_player_position(14,8,13);std::this_thread::sleep_for(std::chrono::milliseconds(6));
        }
        assert(w.is_chunk_loaded(0,0,0));
        for(int x=8;x<=21;++x)for(int z=8;z<=18;++z)
            if(w.get_block_world(x,7,z)!=B::Stone)assert(w.set_block_world(x,7,z,B::Stone));

        model.restore_wild(8,0,{},false,.025f,360,15);
        assert(model.load_model()&&mesh(model).hiddenMaterial=="Sheep_Fur");
        model.piston_displace({14.5f,8,12.5f},false);
        assert(w.set_plant_block_world({14,7,12},B::Grass));
        for(int tick=0;tick<30&&!model.has_wool();++tick){
            model.update(.05f,w);
            model.tick_grazing(.05f,w);
        }
        assert(model.has_wool()&&model.fleece_item()==Sheep_Fleece::wool(15)&&mesh(model).hiddenMaterial.empty());

        Dropped_Item_Manager drops;
        std::stringstream old;old<<v9_magic<<'\n';
        write(old,sheep(10.5,10.5,"Dyed"),9);
        write(old,sheep(14.5,10.5,"Automatic"),9);
        write(old,sheep(18.5,10.5,"Fleece"),9);
        Mobs_Update mobs;mobs.set_hostiles_enabled(false);mobs.load_wild(old);
        Mob_Player_View view;view.position={12.5,8,14.5};view.alive=false;view.overworld=false;
        (void)mobs.update_tick(.05f,view,w,drops);
        assert(find(mobs,"Dyed").fleece_color==0);
        Inventory iv;iv.set_mode(Game_Mode::Survival);
        const auto action=[&](const char* who,B type,bool left=false,bool same=false){
            const auto r=find(mobs,who);
            glm::vec3 eye=r.position+glm::vec3(0,.76f,2.4f),ray(0,0,-1);
            assert(mobs.aim(eye,ray,4.f)>=0);
            if(!same)iv.deserialize("sel 0\nh 0 "+std::to_string(unsigned(type))+" 2\n");
            Mob_Interact_Input click;click.eye=eye;click.look_dir=ray;click.left_click=left;click.right_click=!left;
            click.block_targets_entity=true;click.projectile_damage=left?30.f:0.f;
            click.held_block=type;click.held_stack=iv.get_selected_stack();click.world=&w;click.inventory=&iv;
            click.survival=true;click.player=view;click.player.alive=true;click.player.position=eye;
            return mobs.interact(click,drops);
        };
        const auto red=B(461),blue=B(458),black=B(462);
        assert(action("Dyed",red).cancel_block_actions&&iv.get_selected_stack().count==1);
        assert(action("Dyed",red,false,true).cancel_block_actions&&iv.get_selected_stack().count==1);
        assert(find(mobs,"Dyed").fleece_color==14);
        assert(action("Dyed",B::Shears).cancel_block_actions);
        assert(iv.get_selected_stack().damage==1&&!find(mobs,"Dyed").wool);
        const int wool=count_drop(drops,Sheep_Fleece::wool(14));assert(wool>=1&&wool<=3);
        assert(action("Dyed",blue).cancel_block_actions&&iv.get_selected_stack().count==2&&find(mobs,"Dyed").fleece_color==14);
        for(const auto& [material,color]:std::array<std::pair<B,int>,4>{{{B::Cocoa_Beans,12},{B::Bone_Meal,0},{B::Lapis_Lazuli,11},{B::Soot_Ink,15}}}){
            assert(action("Automatic",material).cancel_block_actions&&iv.get_selected_stack().count==1);
            assert(find(mobs,"Automatic").fleece_color==color);
            assert(action("Automatic",material,false,true).cancel_block_actions&&iv.get_selected_stack().count==1);
        }
        assert(action("Automatic",blue).cancel_block_actions);
        const auto autoSheep=find(mobs,"Automatic");
        auto at=glm::ivec3(glm::floor(autoSheep.position+glm::vec3(0,.25f,0)));
        Item_Stack tool{B::Shears,1};
        assert(mobs.shear_at_dispenser(at,tool,drops)==Mobs_Update::Shear_Result::Applied&&tool.damage==1);
        const auto autoWool=count_drop(drops,Sheep_Fleece::wool(11));assert(autoWool>=1&&autoWool<=3);
        assert(mobs.shear_at_dispenser(at,tool,drops)==Mobs_Update::Shear_Result::No_Target&&tool.damage==1);
        assert(action("Fleece",black).cancel_block_actions);
        (void)action("Fleece",B::Air,true);
        assert(count_drop(drops,Sheep_Fleece::wool(15))==1);
        std::stringstream saved;mobs.save_wild(saved);
        assert(saved.str().starts_with(std::string(magic)+"\n"));
        Mobs_Update loaded;loaded.set_hostiles_enabled(false);loaded.load_wild(saved);
        (void)loaded.update_tick(.05f,view,w,drops);
        assert(find(loaded,"Dyed").fleece_color==14&&!find(loaded,"Dyed").wool);
        assert(find(loaded,"Automatic").fleece_color==11&&!find(loaded,"Automatic").wool);
        std::stringstream parents;parents<<magic<<'\n';
        auto sunny=sheep(9.5,14.5,"Sunny"),cherry=sheep(10.8,14.5,"Cherry");
        sunny.fleece_color=4;cherry.fleece_color=14;
        sunny.breeding.start_love();cherry.breeding.start_love();
        write(parents,sunny);write(parents,cherry);
        Mobs_Update breeding;breeding.set_hostiles_enabled(false);breeding.load_wild(parents);
        int babies=0;
        for(int tick=0;tick<8&&!babies;++tick){
            (void)breeding.update_tick(.05f,view,w,drops);
            std::stringstream offspring;breeding.save_wild(offspring);
            Store family;family.load(offspring);
            family.each([&](const auto& r){
                if(r.group==Group::Passive&&r.kind==1&&r.breeding.is_baby()){
                    assert(r.fleece_color==1&&r.wool);++babies;
                }
            });
        }
        assert(babies==1);
        breeding.shutdown();
        loaded.shutdown();mobs.shutdown();
    }
    Mob::clear_model_cache();
    glfwDestroyWindow(window);glfwTerminate();
    std::cout<<"PASS sixteen fleece models keep face, direct natural sources and dyes spend once, wool matches both shear paths and adult death, regrowth and wild restart preserve colour, lamb inherits orange fleece.\n";
}
