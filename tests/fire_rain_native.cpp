#include "physics/Fire_Simulation.h"
#include <sstream>
#include <iostream>
#include <vector>
using B=Block_Types;
Block_Registry::Block_Registry(){m_properties.resize(1024);m_properties[unsigned(B::Stone)].is_solid=true;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(unsigned(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
bool Block_Registry::is_reserved(Block_ID)const{return false;}
int main(){
 (void)Block_Registry::get_instance();int total=0,passed=0;auto check=[&](bool ok,const char*name){++total;passed+=ok;if(!ok)std::cerr<<"FAIL "<<name<<'\n';};
 glm::ivec3 p{2,2,2};
 // Rain proof touches only exposed tracked fires; a rejected edit cannot spread or disappear.
 {Chunk_Manager w;glm::ivec3 dry{4,2,2};w.blocks[p]=B::Fire;w.blocks[dry]=B::Fire;Fire_Simulation fire;
  std::istringstream in("2 2 2 20\n4 2 2 20\n");fire.load(in);size_t n=0;
  for(int i=0;i<4;++i)n+=fire.tick(.25f,w,[&](glm::ivec3 at){return at==p;});
  std::ostringstream saved;fire.save(saved);check(n==1&&w.blocks[p]==B::Air&&w.blocks[dry]==B::Fire&&saved.str()=="4 2 2 19\n","rain exposure only");}
 {Chunk_Manager w;w.blocks[p]=B::Fire;Fire_Simulation fire;std::istringstream in("2 2 2 20\n");fire.load(in);w.reject=true;
  size_t n=0;for(int i=0;i<4;++i)n+=fire.tick(.25f,w,[](auto){return true;});
  std::ostringstream saved;fire.save(saved);check(n==0&&w.blocks[p]==B::Fire&&saved.str()=="2 2 2 20\n","wet failed edit remains unchanged");
  w.reject=false;for(int i=0;i<4;++i)n+=fire.tick(.25f,w,[](auto){return true;});
  check(n==1&&w.blocks[p]==B::Air,"rain retry");}
 {Chunk_Manager w;w.blocks[p]=B::Fire;w.loaded=false;Fire_Simulation fire;std::istringstream in("2 2 2 20\n");fire.load(in);int proof=0;
  for(int i=0;i<4;++i)fire.tick(.25f,w,[&](auto){++proof;return true;});
  check(proof==0&&w.unloaded_reads==0&&w.blocks[p]==B::Fire,"unloaded fire not queried");}

 {Chunk_Manager w;Fire_Simulation fire;std::stringstream records;
  for(int x=0;x<129;++x){w.blocks[{x,8,0}]=B::Fire;records<<x<<" 8 0 20\n";}
  fire.load(records);size_t n=0;for(int i=0;i<4;++i)n+=fire.tick(.25f,w,[](auto){return true;});
  check(n==128,"existing bound retained");
  for(int i=0;i<4;++i)n+=fire.tick(.25f,w,[](auto){return true;});
  check(n==129,"next wave drains remainder");}
 std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;
}
