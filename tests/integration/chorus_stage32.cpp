#include "glad/gl.h"
#include "input/Input_Manager.h"
#include "entities/player/Chorus_Fruit.h"
#include "world/blocks/Block_Interaction.h"
#include "world/blocks/Container_Session.h"
#include "world/blocks/Block_Shapes.h"
#include "world/crafting/Furnace.h"
#include "world/fluids/Liquid_Bucket.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/items/Dropped_Item.h"
#include <cassert>
#include <chrono>
#include <thread>
#include <iostream>
using V=glm::ivec3;
using B=Block_Types;
const V up{0,1,0};
void load(Chunk_Manager& w,V p) {
 const auto k=w.get_chunk_coords_for_world(p.x,p.y,p.z);
 const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(25);
 while(!w.is_chunk_loaded(k.x,k.y,k.z)&&std::chrono::steady_clock::now()<end){
    w.update_player_position(p.x+.5f,p.y+.5f,p.z+.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(8));
 }
 assert(w.is_chunk_loaded(k.x,k.y,k.z));
}
B get(Chunk_Manager& w,V p){return w.get_block_world(p.x,p.y,p.z);}
void set(Chunk_Manager& w,V p,B b){if(get(w,p)!=b)assert(w.set_block_world(p.x,p.y,p.z,b));}
int main(int argc,char** argv) {
 assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
 auto dir=std::filesystem::path(argv[1]);std::filesystem::create_directories(dir);
 auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::End);gen->set_generation_algorithm(6);
 std::vector<uint32_t> words,again;
 Generation_Overlay central(0,2,0,words);
 gen->place_end_chorus_in_chunk(central);assert(words.empty());
 std::optional<V> root;
 for(int cx=32;cx<46&&!root;++cx)for(int cz=-5;cz<=5&&!root;++cz)for(int cy=1;cy<=3&&!root;++cy){
    Generation_Overlay probe(cx,cy,cz,words);
    collect_generation_overlay(*gen,probe);
    Generation_Overlay duplicate(cx,cy,cz,again);
    collect_generation_overlay(*gen,duplicate);
    assert(words==again);
    probe.replay([&](int x,int y,int z,B type){
       if(type!=B::Chorus_Plant)return;
       const V p=V{cx,cy,cz}*32+V{x,y,z};
       if(gen->get_block(p.x,p.y-1,p.z)==B::End_Stone&&gen->get_block(p.x,p.y,p.z)==B::Air)
         root=p;
    },[](int,int,int,uint8_t){});
 }
 assert(root&&std::hypot(double(root->x),double(root->z))>1000.);
 std::cerr<<"Root "<<root->x<<","<<root->y<<","<<root->z<<"\n";
 World_Settings st;st.seed=31337;st.generation_algorithm=6;st.dimension="end";
 World_File file(dir/"end.json");assert(file.save(st));
 for(int pass=0;pass<2;++pass){
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);load(w,*root);
    assert(get(w,*root-up)==B::End_Stone);
    if(pass==0){
       assert(get(w,*root)==B::Chorus_Plant);
       load(w,*root+up);assert(get(w,*root+up)==B::Chorus_Plant);
       set(w,*root,B::Air);
       assert(w.save_all());
    }else assert(get(w,*root)==B::Air);
 }
 std::cout<<"PASS real seeded UI-world End chunk with chorus, no central growth, deterministic overlay, broken block stays absent after disk reload at "<<root->x<<','<<root->y<<','<<root->z<<'\n';
 Dropped_Item_Manager drops;int fruits=0;
 for(int i=0;i<240;++i){
    std::function<void()> commit;assert(drops.prepare_player_drops(*root,B::Chorus_Plant,true,i%4,{},commit));
    commit();assert(drops.get_items().size()<=1);
    for(auto& item:drops.get_items()){assert(item.stack.type==B::Chorus_Fruit&&item.stack.count==1);++fruits;}
    drops.clear();
 }
 assert(fruits>=65&&fruits<=175);
 auto furnace=Block_Entity::make(Block_Entity_Type::Furnace);
 furnace.slots[Block_Entity_Slots::furnace_input]={B::Chorus_Fruit,1};
 furnace.slots[Block_Entity_Slots::furnace_fuel]={B::Coal,1};
 assert(Furnace::tick(furnace,10.f,Smelting_Registry::get_instance()).completed);
 assert(furnace.slots[Block_Entity_Slots::furnace_output].type==B::Popped_Chorus_Fruit);
 auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);
 Container_Session craft;craft.open(table);Inventory bag;bag.set_mode(Game_Mode::Survival);
 auto make=[&](std::array<B,9> items,B output,int n){
    for(unsigned i=0;i<9;++i)table.slots[i]=items[i]==B::Air?Item_Stack{}:Item_Stack{items[i],1};
    const auto out=craft.peek_crafting_output();assert(out.type==output&&out.count==n);
    craft.quick_move(craft.get_output_slot_index(),bag);assert(bag.has_resource(output,n));
 };
 const auto a=B::Air,e=B::End_Stone,p=B::Purpur_Block,s=B::Purpur_Slab,h=B::Popped_Chorus_Fruit;
 make({e,e,a,e,e,a,a,a,a},B::End_Stone_Bricks,4);
 make({h,h,a,h,h,a,a,a,a},p,4);
 make({p,p,p,a,a,a,a,a,a},s,6);
 make({s,a,a,s,a,a,a,a,a},B::Purpur_Pillar,1);
 make({p,a,a,p,p,a,p,p,p},B::Purpur_Stairs,4);
 make({B::Nether_Ember,a,a,h,a,a,a,a,a},B(423),4);
 make({B::Sun_Stone,a,a,B::Sun_Stone,a,a,a,a,a},B(423),4);
 for(const auto b:{s,B::Purpur_Stairs}){
   const auto shape=get_block_props(b).shape;
   const auto wet=Liquid_Bucket::pour(B::Water_Bucket,b,Half_Block::upper_bit,false,shape);
   assert(wet&&wet->cell==b&&wet->meta==(Half_Block::upper_bit|Waterlogged::bit));
 }
 bool rotate=false;const auto& pillar=get_block_props(B::Purpur_Pillar);
 assert(pillar.resolve_face_uv(0,Block_Meta::axis_x,rotate)==pillar.textures.top);
 assert(pillar.resolve_face_uv(2,Block_Meta::axis_x,rotate)==pillar.textures.side&&rotate);
 std::cout<<"PASS "<<fruits<<"/240 fruit drops, furnace, six new recipes + retained original End Rod recipe, axis and upper-half waterlogging.\n";
 auto flat=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);flat->set_generation_algorithm(6);
 Chunk_Manager w(1,false);w.set_world_generator(flat);w.set_vertical_radius(1);load(w,{16,44,16});
 for(int x=8;x<=24;++x)for(int z=8;z<=24;++z)set(w,{x,43,z},B::Stone);
 Player p1;
 p1.set_position({16.5f,44.f,16.5f});
 auto target=p1.get_position()+glm::vec3(3,0,0);
 assert(Chorus_Fruit::try_relocate(p1,w,[]{return V{3,0,0};})&&p1.get_position()==target);
 const V wet=V(glm::floor(target))+V{1,0,0};
 set(w,wet,B::Water);
 assert(!Chorus_Fruit::try_relocate(p1,w,[]{return V{1,0,0};})&&p1.get_position()==target);
 set(w,wet,B::Stone);
 set(w,wet+up+up,B::Stone);
 assert(!Chorus_Fruit::try_relocate(p1,w,[]{return V{1,1,0};})&&p1.get_position()==target);
 set(w,wet,B::Air);set(w,wet+up+up,B::Air);
 assert(glfwInit());glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
 auto* window=glfwCreateWindow(64,64,"Chorus use",nullptr,nullptr);assert(window);
 {
    Player player;const glm::vec3 start{16.5f,44.f,16.5f};player.set_position(start);
    assert(!player.can_eat());
    Input_Manager input(window);Renderer render;
    Inventory pack;pack.set_mode(Game_Mode::Survival);
    auto* hand=pack.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);*hand={B::Chorus_Fruit,1};
    Block_Interaction act;
    input.record_mouse_button_event(GLFW_MOUSE_BUTTON_RIGHT,GLFW_PRESS);input.update();
    assert(input.latch_tick_input(true));input.begin_tick_input();
    act.update(1.65f,start+glm::vec3(0,1.6f,0),{0,1,0},input,player,w,render,pack,drops);
    assert(hand->is_empty()&&player.get_position()!=start&&player.get_position().y==44.f);
    assert(!player.check_collision(player.get_position(),w));
 }
 glfwDestroyWindow(window);glfwTerminate();
 std::cout<<"PASS held right click at full hunger consumes 1 and teleports to a nearby supported space; water and blocked headroom rejected.\n";
}
