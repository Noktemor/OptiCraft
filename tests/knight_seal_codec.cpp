#include "mobs/Boss_State_Save.h"
#include <cassert>
#include <sstream>
#include <string>
int main(){
    using namespace Boss_State_Save;
    const std::string old="K \"Tester\" 1 2 3 100 0 1 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 \"\"";
    Knight_Record ordinary;
    std::istringstream input(old);
    assert(read(input,ordinary)&&!ordinary.sealed_challenge);
    std::ostringstream original;write(original,ordinary);
    assert(original.str()==old+'\n');
    ordinary.sealed_challenge=true;
    std::ostringstream result;write(result,ordinary);
    assert(result.str()==old+" S\n");
    std::istringstream saved(result.str());
    Knight_Record restored;assert(read(saved,restored)&&restored.sealed_challenge&&restored.health==100.f);
    for(const auto* garbage:{" 1"," S 0"," S S"," SS"," x","S"," S garbage"," x S"}){
        std::istringstream corrupt(old+garbage);
        restored.health=33.f;
        assert(!read(corrupt,restored)&&restored.health==33.f&&restored.sealed_challenge);
    }
    std::istringstream legacy(old+"\r\n");
    assert(read(legacy,restored)&&!restored.sealed_challenge);
}
