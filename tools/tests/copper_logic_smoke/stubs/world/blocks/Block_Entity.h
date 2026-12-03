#pragma once
#include "world/blocks/Block_Types.h"
#include <vector>
enum class Block_Entity_Type{None,Other,Chest,Hopper,Furnace,Copper_Dispenser,Copper_Dropper};
struct Test_Stack{Block_Types type=Block_Types::Air;int count=0;bool is_empty()const{return count<=0||type==Block_Types::Air;}};
inline int max_stack_for(Block_Types){return 64;}
struct Block_Entity{Block_Entity_Type type=Block_Entity_Type::None;std::vector<Test_Stack> slots;int paired_dx=0,paired_dz=0;bool has_pair()const{return paired_dx||paired_dz;}};
inline Block_Entity_Type block_entity_type_for(Block_Types t){return t==Block_Types::Chest?Block_Entity_Type::Chest:Block_Entity_Type::None;}
