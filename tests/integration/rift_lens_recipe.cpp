// Link with tools/link_mesh_fixture.py, then run from the source tree.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "rendering/atlas/Atlas_Registry.h"
#include "world/crafting/Recipe.h"
#include <array>
#include <cassert>
#include <iostream>
int main(){
 assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
 auto& blocks=Block_Registry::get_instance();
 const auto& b=blocks.get_properties(static_cast<Block_ID>(526));
 assert(blocks.get_block_id("Eye Of Ender")==526&&b.textures.top.x!=b.textures.top.z);
 auto id=[&](const char* s){auto v=blocks.get_block_id(s);assert(v);return v;};
 assert(blocks.get_properties(id("Nether Quartz")).drop_id==id("Quartz Crystal"));
 assert(blocks.get_properties(id("Lapis Ore")).drop_id==id("Lapis Lazuli"));
 auto& recipes=Recipe_Registry::get_instance();
 std::array<Item_Stack,9> grid{};
 grid[0]={Block_Types(id("Quartz Crystal")),1};grid[1]={Block_Types(id("Lapis Lazuli")),1};
 const auto match=[&]{const auto* r=recipes.match(grid);return r&&r->output_type==Block_Types(526)&&r->output_count==2;};
 assert(match());std::swap(grid[0],grid[1]);assert(match());
 grid[0]={};assert(!match());
 std::cout<<"PASS production atlas/registry/recipes: lens x2, both permutations, reject missing ingredient, stock drops\n";
}
