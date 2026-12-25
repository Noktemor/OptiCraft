#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Pet_Save.h"
#include "utils/text/Localization.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Inventory.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using K=Aquatic::Kind;namespace W=Wild_Mob_Save;using namespace std::chrono_literals;
static void ck(bool b,const char* what){if(!b)throw std::runtime_error(what);}
static glm::vec3 origin{9.5f,706,9.5f};
static std::vector<Pet_Save::Record> pets(Mobs_Update& m){
    std::ostringstream out;m.save_pets(out);std::istringstream in(out.str());std::string line;std::getline(in,line);
    std::vector<Pet_Save::Record> ret;while(std::getline(in,line)){std::istringstream row(line);Pet_Save::Record r;ck(Pet_Save::read(row,r),"pet parse");ret.push_back(r);}return ret;
}
static std::vector<W::Record> wild(Mobs_Update& m){
    std::ostringstream out;m.save_wild(out);std::istringstream in(out.str());W::Store st;st.load(in);
    std::vector<W::Record> ret;st.each([&](const auto& r){if(r.custom_name=="Bird")ret.push_back(r);});return ret;
}
static Mob_Player_View seed(Mobs_Update& m,Chunk_Manager& w,Dropped_Item_Manager& drops,K kind,bool tamed){
    if(tamed){Pet_Save::Record r;r.kind=kind;r.position=origin;r.health=Aquatic::get(kind).hp;r.state.tamed=true;r.custom_name="Bird";
        std::ostringstream out;out<<Pet_Save::magic<<'\n';Pet_Save::write(out,r);std::istringstream in(out.str());ck(m.load_pets(in),"seed pet");}
    else{W::Record r;r.group=W::Group::Fauna;r.kind=unsigned(kind);r.position=origin;r.hp=Aquatic::get(kind).hp;r.custom_name="Bird";
        std::ostringstream out;out<<W::magic<<'\n';W::write(out,r);std::istringstream in(out.str());m.load_wild(in);}
    Mob_Player_View pv;pv.position=origin+glm::vec3(0,0,1.8f);pv.survival=true;pv.overworld=true;
    m.update_tick(.05f,pv,w,drops);ck(tamed?pets(m).size()==1:wild(m).size()==1,"live bird admitted");return pv;
}
static Mob_Result interact(Mobs_Update& m,Chunk_Manager& w,Dropped_Item_Manager& d,Mob_Player_View pv,Inventory* bag,B held,bool survival,bool hit=false){
    auto ps=pets(m);auto ws=wild(m);ck(ps.size()+ws.size()==1,"one named actor");
    auto pos=ps.empty()?ws.front().position:ps.front().position;
    pv.position=pos+glm::vec3(0,-.5f,1.6f);pv.survival=survival;
    Mob_Interact_Input input;input.player=pv;input.world=&w;input.eye=pv.position+glm::vec3(0,1.62f,0);
    input.look_dir=glm::normalize(pos+glm::vec3(0,.27f,0)-input.eye);
    ck(m.aim(input.eye,input.look_dir,4.f)>=0,"actual raycast");
    const auto name=m.target_name_label();ck(name&&name->text=="Bird","named target");
    input.block_targets_entity=true;input.right_click=!hit;input.left_click=hit;input.survival=survival;
    input.held_block=held;input.inventory=bag;if(bag)input.held_stack=bag->get_selected_stack();
    if(hit)input.projectile_damage=100.f;
    return m.interact(input,d);
}
static int feathers(Dropped_Item_Manager& d){int n=0;for(const auto& i:d.get_items())if(i.stack.type==B::Feather)n+=i.stack.count;return n;}
int main(int argc,char** argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    Localization::get().set_language("en");
    std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"world root");
    World_File file(root/"world.json");World_Settings s;s.name="Whistler food";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";
    ck(file.save(s),"settings");auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);auto key=gen->get_storage_key();
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"fixture");
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,key);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto stop=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(9.5f,706,9.5f);std::this_thread::sleep_for(8ms);}
    ck(w.is_chunk_loaded(0,22,0),"resident");
    for(auto seed_item:{B::Wheat_Seeds,B::Pumpkin_Seeds,B::Melon_Seeds,B::Beetroot_Seeds}){
        {Mobs_Update m;Dropped_Item_Manager d;auto p=seed(m,w,d,K::CrestedWhistler,false);
         ck(interact(m,w,d,p,nullptr,seed_item,false).cancel_block_actions,"Creative feeding admitted");
         ck(pets(m).size()==1&&pets(m)[0].kind==K::CrestedWhistler&&wild(m).empty(),"actual Creative taming");}
        {Mobs_Update m;Dropped_Item_Manager d;auto p=seed(m,w,d,K::CrestedWhistler,false);
         Inventory bag;bag.set_mode(Game_Mode::Survival);ck(bag.add_resource(seed_item,32),"inventory");
         int used=0;while(pets(m).empty()&&used<32){
            ck(interact(m,w,d,p,&bag,seed_item,true).cancel_block_actions,"Survival feeding");
            ++used;ck(bag.get_selected_stack().count==32-used,"exact one seed debit");}
         ck(!pets(m).empty()&&wild(m).empty(),"actual Survival taming");}
    }
    for(bool tamed:{false,true}){
        Mobs_Update m;Dropped_Item_Manager d;auto p=seed(m,w,d,K::CrestedWhistler,tamed);Inventory bag;bag.set_mode(Game_Mode::Survival);ck(bag.add_resource(B::Cookie,3),"cookie bag");
        ck(interact(m,w,d,p,&bag,B::Cookie,true).cancel_block_actions,"toxic food admitted");
        ck(bag.get_selected_stack().count==2&&pets(m).empty()&&wild(m).empty(),"toxic death and exact debit");
        const int n=feathers(d);ck(n>=1&&n<=2,"feathers");m.update_tick(.05f,p,w,d);ck(feathers(d)==n,"no duplicate feathers");
    }
    {Mobs_Update m;Dropped_Item_Manager d;auto p=seed(m,w,d,K::CrestedWhistler,true);
     ck(interact(m,w,d,p,nullptr,B::Cookie,false).cancel_block_actions&&pets(m).empty()&&feathers(d)==0,"Creative toxic death without Survival reward");}
    {Mobs_Update m;Dropped_Item_Manager d;auto p=seed(m,w,d,K::Cat,true);Inventory bag;bag.set_mode(Game_Mode::Survival);ck(bag.add_resource(B::Cookie,3),"control cookie");
     interact(m,w,d,p,&bag,B::Cookie,true);ck(bag.get_selected_stack().count==3&&pets(m).size()==1&&pets(m)[0].health==10&&feathers(d)==0,"cat unaffected");}
    {Mobs_Update m;Dropped_Item_Manager d;auto p=seed(m,w,d,K::CrestedWhistler,false);Inventory bag;bag.set_mode(Game_Mode::Survival);ck(bag.add_resource(B::Wheat_Seeds,3),"wrong held");
     ck(interact(m,w,d,p,&bag,B::Cookie,true).cancel_block_actions&&wild(m).size()==1&&feathers(d)==0&&bag.get_selected_stack().count==3,"mismatched selected item rejects before killing");}
    {Mobs_Update m;Dropped_Item_Manager d;auto p=seed(m,w,d,K::CrestedWhistler,false);
     interact(m,w,d,p,nullptr,B::Air,true,true);ck(wild(m).empty()&&feathers(d)>=1&&feathers(d)<=2,"ordinary kill feathers");}
    std::cout<<"PASS four seed types in Creative and Survival, toxic cookie wild/tamed, other species and invalid item controls, ordinary feather loot.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
