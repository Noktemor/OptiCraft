#pragma once
#include <string>

class World_File;
class Chunk_Block_Grid;

// Worker-side storage lookup. Failure, stale/corrupt records and a proven
// absence are deliberately distinct. Only Absent permits procedural fill.
namespace World_Chunk_Read {
enum class Result {Loaded,Absent,Unavailable};
Result load(const World_File& world,int x,int y,int z,
            const std::string& folder,Chunk_Block_Grid& blocks,bool* procedural_cache=nullptr);
}
