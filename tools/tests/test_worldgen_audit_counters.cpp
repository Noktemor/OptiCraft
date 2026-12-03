#include "rendering/vulkan/worldgen/WorldgenParityAudit.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <stdexcept>
int main(){
 Atlas_Registry::get_instance().load_all("assets/atlases",false);(void)Block_Registry::get_instance();
 World_Generator generator("",123,Dimension_Id::Void_Test);generator.set_generation_algorithm(4);
 std::array<uint32_t,16384> blocks{};std::array<uint32_t,8192> metadata{};
 using namespace OptiCraft::Vulkan;
 auditWorldgenWords(generator,0,1,0,blocks,metadata);
 blocks[0]=uint32_t(Block_Types::Stone);metadata[0]=1;
 auditWorldgenWords(generator,0,1,0,blocks,metadata);
 const auto& c=worldgenParityCounters;
 if(c.chunks!=2||c.mismatchedChunks!=1||c.mismatchedBlocks!=1||c.mismatchedMetadata!=1)throw std::runtime_error("Audit counter mismatch");
}
