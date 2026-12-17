// Test the production parsers and matching logic against the shipped catalog.
#include "world/crafting/Recipe.h"
#include "world/crafting/Smelting.h"
#include "world/crafting/Recipe_Book.h"
#include "world/progression/Advancement_Ledger.h"
#include <sstream>
#include "utils/text/Json.h"
#include <cassert>
#include <algorithm>

Block_Registry::Block_Registry(){
    m_properties.resize(1024);
    const auto root=parse_json_file("assets/blocks.json");
    const auto* blocks=root.find("blocks");assert(blocks&&blocks->is_array());
    for(const auto& b:blocks->array_value){
        const auto id=b.find("id")->number_value;
        if(id<0||id>=double(m_properties.size()))continue;
        const auto i=static_cast<Block_ID>(id);
        m_properties[i].name=b.find("name")->string_value;
    }
}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(Block_Types t)const{return m_properties.at(static_cast<size_t>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
Block_ID Block_Registry::get_block_id(const std::string& n)const{
    for(size_t i=1;i<m_properties.size();++i)if(m_properties[i].name==n)return static_cast<Block_ID>(i);
    return 0;
}
int main(){
    const auto& blocks=Block_Registry::get_instance();
    const auto& recipes=Recipe_Registry::get_instance();
    const auto& smelting=Smelting_Registry::get_instance();
    auto type=[&](const std::string& name){const auto id=blocks.get_block_id(name);assert(id!=0);return Block_Types(id);};
    auto stack=[&](const std::string& name){return Item_Stack{type(name),64};};
    auto matches=[&](const auto& grid,const std::string& product,int amount){
        const auto* found=recipes.match(grid);
        assert(found&&found->output_type==type(product)&&found->output_count==amount);
    };
    // Пустая сетка ничего не производит; плетёный шнур даёт две натяжные нити.
    {
        std::array<Item_Stack, 9> grid{};
        assert(recipes.match(grid) == nullptr);
        grid[4] = Item_Stack{type("Woven Cord"), 1};
        matches(grid, "Tension Thread", 2);
        grid[8] = stack("Sand");
        assert(recipes.match(grid) == nullptr);
    }
    const std::array<std::string,16> colors={"White","Orange","Magenta","Light Blue","Yellow","Lime","Pink",
        "Gray","Light Gray","Cyan","Purple","Blue","Brown","Green","Red","Black"};
    for(unsigned j=0;j<colors.size();++j){
        const auto& c=colors[j];
        std::array<Item_Stack,9> g;
        std::fill_n(g.begin(),4,stack("Sand"));
        std::fill_n(g.begin()+4,4,stack("Gravel"));
        g[8]=stack(c+" Dye");
        matches(g,c+" Concrete Powder",8);
        std::reverse(g.begin(),g.end());
        matches(g,c+" Concrete Powder",8);
        g[0]={};assert(!recipes.match(g));
        for(auto [base,result]:std::array<std::pair<const char*,const char*>,2>{{{"Fired Clay"," Fired Clay"},{"Glass"," Tinted Glass"}}}){
            g.fill(stack(base));g[4]=stack(c+" Dye");
            matches(g,c+result,8);
        }
        const auto* cooked=smelting.find(type(c+" Fired Clay"));
        assert(cooked&&cooked->output==type(c+" Glazed Tiles"));
    }
    std::array<Item_Stack,9> resonator;
    resonator.fill(stack("Oak Planks"));
    resonator[0]=stack("Birch Planks");
    resonator[4]=stack("Copper Wire");
    matches(resonator,"Copper Resonator",1);
    resonator[4]={};
    matches(resonator,"Chest",1);
    const auto book=Recipe_Book::cards();
    assert(book.size()==recipes.entries().size()+smelting.entries().size());
    assert(Recipe_Book::filter(book,"  FISHING_ROD  ").size()==1);
    assert(Recipe_Book::filter(book,"(does not occur)").empty());
    const auto heat=Recipe_Book::filter(book,"raw fish");
    assert(std::ranges::any_of(heat,[&](auto p){return book[p].heat&&book[p].heat->input==type("Raw Fish");}));
    assert(Recipe_Book::normalized(" A_White-Glass ")=="a white glass");
    Advancements::Ledger ledger;
    assert(ledger.earn(Advancements::Id::Mine,3)&&!ledger.earn(Advancements::Id::Mine,5));
    assert(ledger.earn(Advancements::Id::Craft,4));
    std::stringstream snap;ledger.write(snap);Advancements::Ledger reopened;
    assert(reopened.read(snap)&&reopened.count()==2&&reopened.day(Advancements::Id::Mine)==3);
    std::istringstream corrupt("OPTICRAFT_ADVANCEMENTS 1\n-1 -1 -2\n");
    assert(!reopened.read(corrupt)&&reopened.count()==2&&!reopened.dirty());
    std::array<Item_Stack,9> fishing{};
    fishing[0]=stack("White Wool");
    matches(fishing,"Woven Cord",2);
    fishing={};
    fishing[2]=fishing[4]=fishing[6]=stack("Stick");
    fishing[5]=fishing[8]=stack("Woven Cord");
    matches(fishing,"Fishing Rod",1);
    std::array<Item_Stack,9> cart{};
    for(const auto i:{0,2,3,4,5})cart[i]=stack("Iron Ingot");
    matches(cart,"Rail Cart",1);
    std::array<Item_Stack,9> shield{};
    for(auto i:{0,2,3,4,5,7})shield[i]=stack("Oak Planks");
    shield[1]=stack("Iron Ingot");
    matches(shield,"Banded Shield",1);
    std::array<Item_Stack,9> axe{};
    const auto plank=stack("Oak Planks"),stick=stack("Stick");
    axe[0]=axe[1]=axe[3]=plank;axe[4]=axe[7]=stick;
    matches(axe,"Wooden Axe",1);
    for(int row=0;row<3;++row)std::swap(axe[3*row],axe[3*row+2]);
    matches(axe,"Wooden Axe",1);
    axe[0]=stack("Red Concrete");assert(!recipes.match(axe));
}
