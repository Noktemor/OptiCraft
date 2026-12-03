#include "world/dimensions/Dimension.h"
#include <algorithm>
#include <cassert>
#include <iostream>
#include <string>

int main() {
    const Dimension_Info* old_name = find_dimension_info("end");
    const Dimension_Info* public_name = find_dimension_info("rift");
    const Dimension_Info* localized_name = find_dimension_info("разлом");
    assert(old_name != nullptr && public_name == old_name && localized_name == old_name);
    assert(old_name->terrain == Terrain_Mode::End);
    assert(std::string(old_name->display_name) == "Разлом");
    assert(std::string(old_name->name) == "end");
    assert(old_name->storage_key("world") == "end_world");
    assert(dimension_from_name("rift") == Dimension_Id::End);
    assert(dimension_from_name("end") == Dimension_Id::End);
    const auto names = dimension_names();
    assert(std::find(names.begin(),names.end(),"rift") != names.end());
    assert(std::find(names.begin(),names.end(),"end") == names.end());
    std::cout << "Rift public names/legacy End storage: PASS\n";
}
