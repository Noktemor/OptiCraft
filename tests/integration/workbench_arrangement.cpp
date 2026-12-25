// Compile with the isolated helper include directory first, and link via
// tools/link_mesh_fixture.py to a Release app using the real assets/recipes.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "world/crafting/Workbench_Arrangement.h"
#include "world/blocks/Bookshelf.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Container_Session.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <random>

using B=Block_Types;
using G=std::array<Item_Stack,9>;

static void assignments(){
    namespace D=Workbench_Arrangement::Detail;
    std::array<uint64_t,D::cells> edges{};
    std::array<uint8_t,D::stock> cap{};
    std::array<uint8_t,D::cells> from{};
    cap[0]=cap[1]=1;edges[0]=3;edges[1]=1;
    assert(D::assign(edges,cap,from)&&from[0]==1&&from[1]==0);
    std::mt19937 rng(135);
    for(int trial=0;trial<8192;++trial){
        edges.fill(0);cap.fill(0);from.fill(255);
        const unsigned rows=1+rng()%6,slots=1+rng()%6;
        for(unsigned j=0;j<slots;++j)cap[j]=rng()%3;
        for(unsigned i=0;i<rows;++i)edges[i]=1+rng()%((1u<<slots)-1);
        auto free=cap;
        const auto oracle=[&](auto&& self,unsigned i)->bool{
            if(i==rows)return true;
            for(unsigned j=0;j<slots;++j)if(free[j]&&(edges[i]&(uint64_t(1)<<j))){
                --free[j];const bool result=self(self,i+1);++free[j];
                if(result)return true;
            }
            return false;
        };
        const bool ok=D::assign(edges,cap,from);assert(ok==oracle(oracle,0));
        if(ok)for(unsigned i=0;i<rows;++i){
            const auto j=from[i];
            assert(j<slots&&free[j]&&(edges[i]&(uint64_t(1)<<j)));--free[j];
        }
    }
}

int main(){
    assignments();
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    auto& registry=Recipe_Registry::get_instance();
    auto& blocks=Block_Registry::get_instance();
    const auto get=[&](const char* n)->const Recipe& {
        for(const auto& r:registry.entries())if(r.name==n)return r;
        assert(false);std::abort();
    };
    const auto type=[&](const char* n){const auto id=blocks.get_block_id(n);assert(id);return B(id);};
    const auto& shelf=get("bookshelf");
    const auto& lens=get("rift_lens");
    const auto book=type("Book"),oak=type("Oak Planks"),birch=type("Birch Planks"),spruce=type("Spruce Planks");
    const auto slot=[](Inventory& v,std::size_t i)->Item_Stack&{return *v.get_panel_slot_mutable(i);};
    const auto same=[](const auto& a,const auto& b){
        for(std::size_t i=0;i<a.size();++i)
            if(a[i].count!=b[i].count||!Item_Stack_Transfer::same(a[i],b[i]))return false;
        return true;
    };
    const auto saved=[](const Inventory& v){
        std::array<Item_Stack,Inventory::k_panel_slot_count> slots{};
        for(std::size_t i=0;i<slots.size();++i)slots[i]=v.get_panel_slot(i);
        return slots;
    };
    Inventory v;v.set_mode(Game_Mode::Survival);
    slot(v,0)=Item_Stack{book,3};slot(v,0).custom_name="Preserve my books";
    slot(v,1)=Item_Stack{oak,4};slot(v,1).damage=1;
    slot(v,2)=Item_Stack{spruce,5};slot(v,2).anvil_work=1;
    slot(v,3)=Item_Stack{birch,5};slot(v,3).future_enchants[0]=1;
    slot(v,4)=Item_Stack{spruce,5};slot(v,4).survey_id=849;
    slot(v,5)=Item_Stack{birch,5};slot(v,5).coffer=std::make_shared<const std::string>("protected");
    slot(v,7)=Item_Stack{book,2};slot(v,8)=Item_Stack{oak,2};slot(v,20)=Item_Stack{birch,2};slot(v,35)=Item_Stack{spruce,2};
    G grid{};
    const auto todo=saved(v);
    assert(!Workbench_Arrangement::prepare(shelf,v,grid)&&same(grid,G{})&&same(saved(v),todo));
    slot(v,30)=Item_Stack{book,2};
    const auto funded=saved(v);
    v.set_carried_stack({B::Stone,1});assert(!Workbench_Arrangement::prepare(shelf,v,grid));v.set_carried_stack({});
    v.set_mode(Game_Mode::Creative);assert(!Workbench_Arrangement::prepare(shelf,v,grid));v.set_mode(Game_Mode::Survival);
    assert(!Workbench_Arrangement::prepare(shelf,v,std::span<Item_Stack>(grid).first<8>()));
    auto forged=shelf;forged.shaped_width=99;assert(!Workbench_Arrangement::prepare(forged,v,grid));
    grid[8]=Item_Stack{B::Stone,1};assert(!Workbench_Arrangement::prepare(shelf,v,grid));grid[8]={};
    grid[8].custom_name="Hidden broken state";assert(!Workbench_Arrangement::prepare(shelf,v,grid));grid[8]={};
    assert(same(saved(v),funded)&&same(grid,G{}));

    auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);
    Container_Session session;session.open(table);
    assert(!session.has_carried()&&session.peek_crafting_output().is_empty());
    assert(Workbench_Arrangement::prepare(shelf,v,table.slots));
    assert(session.peek_crafting_output().type==Bookshelf::block&&session.get_carried().is_empty());
    assert(!Workbench_Arrangement::prepare(shelf,v,table.slots));
    assert(slot(v,0).count==3&&slot(v,0).custom_name=="Preserve my books");
    assert(slot(v,1).count==4&&slot(v,1).damage==1);
    assert(slot(v,2).count==5&&slot(v,2).anvil_work==1);
    assert(slot(v,3).count==5&&slot(v,3).future_enchants[0]==1);
    assert(slot(v,4).count==5&&slot(v,4).survey_id==849);
    assert(slot(v,5).count==5&&slot(v,5).coffer);
    assert(slot(v,7).is_empty()&&slot(v,8).is_empty()&&slot(v,20).is_empty()&&slot(v,35).is_empty()&&slot(v,30).count==1);
    for(int i:{3,4,5})assert(table.slots[i].count==1&&table.slots[i].type==book);
    const auto before_craft=table.slots;
    session.click_slot(session.get_output_slot_index(),v);
    assert(session.get_carried().type==Bookshelf::block&&session.get_carried().count==1&&session.peek_crafting_output().is_empty());
    session.click_slot(session.get_output_slot_index(),v);
    assert(session.get_carried().count==1&&std::all_of(table.slots.begin(),table.slots.end(),Workbench_Arrangement::Detail::blank));

    Inventory standard;standard.set_mode(Game_Mode::Survival);
    slot(standard,7)={book,2};slot(standard,8)={oak,2};slot(standard,20)={birch,2};slot(standard,35)={spruce,2};slot(standard,30)={book,2};
    assert(Workbench_Arrangement::prepare(shelf,standard,grid)&&same(grid,before_craft));
    auto alias=std::span<Item_Stack>(&slot(standard,9),9);
    assert(!Workbench_Arrangement::prepare(shelf,standard,alias));

    Inventory raw;raw.set_mode(Game_Mode::Survival);
    const auto quartz=type("Quartz Crystal"),lapis=type("Lapis Lazuli");
    slot(raw,34)={quartz,4};slot(raw,35)={lapis,2};
    G shapeless{};
    assert(Workbench_Arrangement::prepare(lens,raw,shapeless)&&registry.match(shapeless)==&lens);
    assert(slot(raw,34).count==3&&slot(raw,35).count==1);
    assert(std::count_if(shapeless.begin(),shapeless.end(),[](const Item_Stack& a){return !a.is_empty();})==2);

    std::cout<<"PASS bounded augmenting 8192 allocation oracles, actual shelf and shapeless Rift Lens, deterministic 36-slot transfer, refused corruption/alias/shortage/stale/duplicate, normal output stays separate.\n";
}
