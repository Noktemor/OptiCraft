// Production asset loaders, no window or OpenGL context required.
#include "rendering/atlas/Atlas_Registry.h"
#include "world/crafting/Recipe.h"
#include <array>
#include <cassert>
#include <iostream>
int main(){
 assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
 auto& blocks=Block_Registry::get_instance();
 assert(blocks.get_block_id("Anchor Vault")==1237);
 const auto& b=blocks.get_properties(static_cast<Block_ID>(1237));
 assert(b.is_solid&&!b.is_transparent&&b.drop_id==1237);
 assert(b.textures.top.x!=b.textures.top.z&&b.textures.side.x!=b.textures.side.z&&b.textures.bottom.x!=b.textures.bottom.z);
 assert(b.textures.top!=b.textures.side&&b.textures.bottom!=b.textures.top);
 auto& recipes=Recipe_Registry::get_instance();
 std::array<Item_Stack,9> grid;grid.fill({Block_Types(blocks.get_block_id("Blackglass")),1});
 grid[4]={Block_Types(blocks.get_block_id("Rift Crystal")),1};
 auto matches=[&]{const auto* recipe=recipes.match(grid);return recipe&&recipe->output_type==Block_Types(1237)&&recipe->output_count==1;};
 assert(matches());
 std::swap(grid[4],grid[0]);assert(!matches());std::swap(grid[4],grid[0]);
 grid[8]={};assert(!matches());
 std::cout<<"PASS: production block atlas, opaque self-drop block, exact shaped recipe and two negative cases\n";
}
