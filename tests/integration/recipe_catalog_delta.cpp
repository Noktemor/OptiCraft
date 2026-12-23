// Exact production Recipe_Registry. enumerate is run once under old assets;
// evaluate reads the shared ordered grid universe under each asset input.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "rendering/atlas/Atlas_Registry.h"
#include "world/crafting/Recipe_Book.h"
#include "world/crafting/Recipe_Knowledge.h"
#include "world/crafting/Workbench_Arrangement.h"
#include "utils/text/Json.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <numeric>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace fs=std::filesystem;
using Grid=std::array<unsigned,9>;
using B=Block_Types;
using Recipe_Book::Ingredient;
static constexpr std::array<std::string_view,5> fixed{
    "generated_iron_trapdoor","generated_gold_trapdoor","generated_copper_trapdoor","hunter_bench","brew_empty_flask"};
static constexpr std::array<std::string_view,15> removed{
    "wooden_axe_mirrored","wooden_hoe_mirrored","stone_axe_mirrored","stone_hoe_mirrored",
    "iron_axe_mirrored","iron_hoe_mirrored","diamond_axe_mirrored","diamond_hoe_mirrored",
    "wooden_spear_mirrored","stone_spear_mirrored","iron_spear_mirrored","diamond_spear_mirrored",
    "iron_rapier_mirrored","diamond_rapier_mirrored","white_dye_from_oxeye"};

struct Universe {
    std::map<Grid,std::string_view> grids;
    void add(const Grid& g,std::string_view expected={}) {
        auto [it,inserted]=grids.try_emplace(g,expected);
        if(!inserted&&!expected.empty()){
            assert(it->second.empty()||it->second==expected);
            it->second=expected;
        }
    }
};
static void map_and_mirror(Universe& u,const Grid& g,int w,int h,std::string_view tag={}){
    for(int y=0;y<=3-h;++y)for(int x=0;x<=3-w;++x)
        for(bool flipped:{false,true}){
            Grid pos{};
            for(int iy=0;iy<h;++iy)for(int ix=0;ix<w;++ix)
                pos[3*(y+iy)+x+ix]=g[3*iy+(flipped?w-1-ix:ix)];
            u.add(pos,tag);
        }
}
static void sample_permutations(Universe& u,const Grid& g,std::mt19937& rng) {
    auto copy=g;
    std::sort(copy.begin(),copy.end());u.add(copy);
    std::reverse(copy.begin(),copy.end());u.add(copy);
    for(int i=0;i<16;++i){std::shuffle(copy.begin(),copy.end(),rng);u.add(copy);}
}
static void enumerate(Universe& u,const Recipe_Registry& reg,const Block_Registry& blocks){
    assert(reg.entries().size()==691);
    const auto id=[&](const char* key){const auto n=blocks.get_block_id(key);assert(n);return unsigned(n);};
    std::mt19937 rng(136);
    for(const auto& recipe:reg.entries()){
        const auto pattern=Recipe_Book::pattern(recipe);
        Grid base{};
        std::array<std::span<const B>,9> alternatives;
        const auto emit=[&](const Grid& value){
            if(recipe.shapeless)sample_permutations(u,value,rng);
            else map_and_mirror(u,value,recipe.shaped_width,recipe.shaped_height);
        };
        for(unsigned cell=0;cell<9;++cell){
            auto p=pattern[cell];
            if(p.tag<0)base[cell]=unsigned(p.item);
            else{
                alternatives[cell]=reg.tag_members(p.tag);
                assert(!alternatives[cell].empty());
                base[cell]=unsigned(alternatives[cell].front());
            }
        }
        emit(base);
        auto alternate=base;
        for(unsigned cell=0;cell<9;++cell)if(!alternatives[cell].empty()){
            for(auto n:alternatives[cell]){
                auto variant=base;variant[cell]=unsigned(n);emit(variant);
            }
            alternate[cell]=unsigned(alternatives[cell].back());
        }
        emit(alternate);
        // Exhaust every mixed-material witness of the removed exact mirror
        // definitions, including the all-wood 16^3 case, and both directions.
        if(recipe.name.ends_with("_mirrored")){
            auto product=base;
            const auto all=[&](auto&& self,unsigned cell)->void{
                if(cell==9){emit(product);return;}
                if(alternatives[cell].empty()){self(self,cell+1);return;}
                for(B n:alternatives[cell]){product[cell]=unsigned(n);self(self,cell+1);}
            };
            all(all,0);
        }
    }

    // This is the complete set matched by each new recipe: exhaustive bounding
    // box placements/allow_mirrored symmetry, and every unique shapeless multiset
    // permutation for the Hunter Bench. None of these patterns contains a tag.
    for(unsigned i=0;i<3;++i){
        const auto metal=id(std::array{"Iron Ingot","Gold Ingot","Copper Ingot"}[i]);
        map_and_mirror(u,Grid{metal,metal,0,metal,metal,0,0,0,0},2,2,fixed[i]);
    }
    const auto planks=id("Oak Planks"),stick=id("Stick"),leather=id("Leather"),glass=id("Glass");
    Grid multi{planks,planks,planks,planks,stick,stick,leather,0,0};
    std::sort(multi.begin(),multi.end());
    do {u.add(multi,fixed[3]);} while(std::next_permutation(multi.begin(),multi.end()));
    map_and_mirror(u,Grid{glass,stick,glass,0,glass,0,0,0,0},3,2,fixed[4]);

    // Adversarial negatives, formerly winning old layouts included above.
    const auto existing=u.grids;
    for(const auto& [g,name]:existing)if(!name.empty()&&name!=fixed[3]){
        for(unsigned i=0;i<9;++i){
            auto missing=g;missing[i]=0;u.add(missing);
            auto extra=g;extra[i]=id("Stone");u.add(extra);
        }
    }
    sample_permutations(u,Grid{planks,planks,planks,planks,stick,stick,0,0,0},rng);
    sample_permutations(u,Grid{planks,planks,planks,planks,stick,stick,id("Birch Planks"),0,0},rng);
    u.add(Grid{});
    std::vector<unsigned> population;
    for(unsigned i=1;i<k_max_block_types;++i)
        if(blocks.is_known(static_cast<Block_ID>(i))&&!blocks.is_reserved(static_cast<Block_ID>(i)))population.push_back(i);
    for(unsigned i=0;i<4096;++i){
        Grid r{};
        for(auto& t:r)if(rng()%3==0)t=population[rng()%population.size()];
        u.add(r);
    }
}
static const Recipe* evaluate(const Recipe_Registry& reg,const Grid& g,int count) {
    std::array<Item_Stack,9> grid{};
    for(unsigned i=0;i<9;++i)if(g[i])grid[i]=Item_Stack{B(g[i]),count};
    return reg.match(grid);
}
static void journal(const Recipe_Registry& reg,const fs::path& path) {
    assert(reg.entries().size()==676);
    const auto cards=Recipe_Book::cards();
    for(auto k:removed)assert(std::none_of(cards.begin(),cards.end(),[&](const auto& c){return c.craft&&c.craft->name==k;}));
    for(auto k:fixed)assert(std::count_if(cards.begin(),cards.end(),[&](const auto& c){return c.craft&&c.craft->name==k;})==1);
    const auto learned=path/"recipes_known.txt";
    assert(fs::create_directory(path));
    {
        std::ofstream seed(learned);seed<<Recipe_Knowledge::header<<"\nwooden_axe_mirrored\nwooden_axe\nwhite_dye_from_oxeye\nscribe_shelf\n";
    }
    std::ifstream fin(learned);const std::string before((std::istreambuf_iterator<char>(fin)),{});
    Recipe_Knowledge::Ledger ledger;
    assert(ledger.open(learned)&&ledger.available()&&!ledger.dirty()&&ledger.count()==4&&ledger.known("scribe_shelf"));
    assert(ledger.known("wooden_axe_mirrored")&&ledger.known("white_dye_from_oxeye"));
    std::ifstream after_open(learned);assert(std::string((std::istreambuf_iterator<char>(after_open)),{})==before);
    assert(ledger.learn("hunter_bench"));
    const auto next=path/"next.txt";
    {std::ofstream out(next);ledger.write(out);assert(out);}
    Recipe_Knowledge::Ledger reopened;assert(reopened.open(next)&&reopened.count()==5&&reopened.known("hunter_bench")&&
       reopened.known("white_dye_from_oxeye")&&reopened.known("scribe_shelf"));
    std::cout<<"PASS journal preserves old keys without surfacing dead or duplicated cards, new keys remain discoverable.\n";
}
int main(int argc,char** argv){
    assert(argc>=3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const auto& reg=Recipe_Registry::get_instance();
    const auto& blocks=Block_Registry::get_instance();
    const std::string mode=argv[1];
    if(mode=="enumerate"){
        Universe u;enumerate(u,reg,blocks);
        std::ofstream out(argv[2]);assert(out);
        for(const auto& [g,tag]:u.grids){
            for(unsigned v:g)out<<v<<' ';
            out<<(tag.empty()?"-":tag)<<'\n';
        }
        assert(out);
        std::cout<<"GRIDS "<<u.grids.size()<<'\n';
    }else if(mode=="evaluate"){
        assert(argc==4);
        std::ifstream in(argv[2]);std::ofstream out(argv[3]);assert(in&&out);
        Grid g{};std::string tag;
        for(;in>>g[0];){
            for(unsigned i=1;i<9;++i)assert(in>>g[i]);
            assert(in>>tag);
            const auto* r=evaluate(reg,g,1);
            assert(evaluate(reg,g,3)==r); // Existing Registry counts occupied cells, not stack size.
            if(r)out<<r->name<<'\t'<<unsigned(r->output_type)<<'\t'<<r->output_count<<'\n';
            else out<<"-\t0\t0\n";
        }
        assert(in.eof()&&out);
    }else if(mode=="journal")journal(reg,argv[2]);
    else assert(false);
}
