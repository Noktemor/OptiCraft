#include "world/lighting/Light_Local_Readiness.h"
#include "world/lighting/Cooperative_Local_Block_Light.h"
#include "world/lighting/Cooperative_Local_Sky_Light.h"
#include "world/lighting/Light_Row_Frontier.h"
#include "world/chunks/Resident_Sky_Edit_Queue.h"
#include "world/chunks/Sliced_Sky_Columns.h"
#include <cassert>
#include <iostream>
#include <array>
int main(){
    using namespace Light_Local_Readiness;
    assert(merge(State::Unknown,State::Pending)==State::Pending);
    assert(merge(State::Ready,State::Unknown)==State::Unknown);
    assert(postpone({State::Pending,State::Pending},true));
    assert(!postpone({State::Pending,State::Ready},true));
    assert(!postpone({State::Pending,State::Unknown},true));
    assert(postpone({State::Pending,State::Ready},false));
    assert(!near(INT32_MIN,INT32_MAX,2));
    std::array<int,4> vals{0,1,2,3};size_t budget=2;
    assert(bounded(vals,budget,[](int v){return v==3;})==State::Unknown&&budget==0);
    Cooperative_Local_Block_Light block;
    block.enqueue({0,0,0},{0,0,0,31,31,31});
    budget=64;assert(block.readiness({32,0,0,63,31,31},budget)==State::Pending); // shell
    budget=64;assert(block.readiness({64,0,0,95,31,31},budget)==State::Ready);
    budget=0;assert(block.readiness({64,0,0,95,31,31},budget)==State::Unknown);
    Cooperative_Local_Sky_Light sky;
    sky.enqueue({0,0,0},{0,0,0,31,31,31});
    budget=64;assert(sky.readiness({40,-200,0,63,-169,31},budget)==State::Pending); // direct sky extends vertically
    budget=64;assert(sky.readiness({48,-200,0,79,-169,31},budget)==State::Ready);
    budget=0;assert(sky.readiness({48,-200,0,79,-169,31},budget)==State::Unknown);
    Light_Row_Frontier rows;rows.push_row({0,0,0,0,14},1);
    budget=64;assert(rows.readiness(budget,[](auto k){return near(k.cx,2,2);})==State::Pending);
    budget=64;assert(rows.readiness(budget,[](auto k){return near(k.cx,3,2);})==State::Ready);
    budget=0;assert(rows.readiness(budget,[](auto){return false;})==State::Unknown);
    Resident_Sky_Edit_Queue edits;edits.enqueue(-1,2,31);
    assert(edits.active_contains(-1,0));edits.set_column_resident(-1,0,false);
    assert(!edits.active_contains(-1,0)&&edits.has_dormant());
    Sliced_Sky_Columns slices;slices.start(123);assert(slices.active_key()==123);slices.clear();assert(!slices.active_key());
    std::cout<<"bounded local readiness, channels, shell, downward sky and dormant state PASS\n";
}
