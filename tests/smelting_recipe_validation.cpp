// Real Smelting_Registry JSON loader with small item registry fixture.
#include "world/crafting/Smelting.h"
#include <iostream>
#include <fstream>
#include <filesystem>
using B=Block_Types;
Block_Registry::Block_Registry(){m_properties.resize(1024);for(size_t i=1;i<m_properties.size();++i)m_properties[i].name="item"+std::to_string(i);m_properties[82].max_durability=100;}
Block_Registry& Block_Registry::get_instance(){static Block_Registry r;return r;}
const Block_Properties& Block_Registry::get_properties(B t)const{return m_properties.at(static_cast<size_t>(t));}
const Block_Properties& Block_Registry::get_properties(Block_ID t)const{return m_properties.at(t);}
Block_ID Block_Registry::get_block_id(const std::string& name)const{for(size_t i=1;i<m_properties.size();++i)if(m_properties[i].name==name)return static_cast<Block_ID>(i);return 0;}
int main(){std::filesystem::create_directory("assets");{std::ofstream f("assets/smelting.json");f<<R"({"smelting":[
{"input":"item1","output":"item2","count":1,"time":10},
{"input":"item3","output":"item2","count":64,"time":0.05},
{"input":"item4","output":"item2","count":65},
{"input":"item5","output":"item82","count":2},
{"input":"item6","output":"item82","count":1},
{"input":"item7","output":"item2","count":0},
{"input":"item8","output":"item2","time":-1},
{"input":"item9","output":"item2","time":1e40},
{"input":"item10","output":"item2","count":1e40},
{"input":"item11","output":"item2"}],
"fuels":[{"item":"item12","burn_time":8},{"item":"item13","burn_time":-1},{"item":"item14","burn_time":1e40}]})";}
const auto& r=Smelting_Registry::get_instance();int pass=0,total=0;auto ck=[&](bool b,const char* s){++total;pass+=b;if(!b)std::cout<<"FAIL "<<s<<'\n';};auto recipe=[&](int id){return r.find(static_cast<B>(id));};auto valid=[&](int id,int count,float time){auto* x=recipe(id);return x&&x->output_count==count&&x->time_seconds==time;};ck(valid(1,1,10),"ordinary recipe");ck(valid(3,64,.1f),"exact limit and minimum duration");ck(!recipe(4),"oversized stack");ck(!recipe(5),"nonstackable result");ck(valid(6,1,10),"one nonstackable result");ck(!recipe(7),"zero count");ck(!recipe(8),"negative duration");ck(!recipe(9),"duration exceeds float");ck(!recipe(10),"count exceeds integer");ck(valid(11,1,10),"default parameters");ck(r.get_fuel_time(static_cast<B>(12))==8,"valid fuel");ck(r.get_fuel_time(static_cast<B>(13))==0,"negative fuel");ck(r.get_fuel_time(static_cast<B>(14))==0,"overflow fuel");std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass!=total;}
