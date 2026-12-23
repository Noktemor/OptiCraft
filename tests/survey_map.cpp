#include "world/survey/Survey_Map.h"
#include "world/survey/Survey_Copy.h"
#include <cassert>
#include <sstream>

int main(){
    using namespace Survey_Map;
    assert(origin_for_world(0)==0&&origin_for_world(191)==0&&origin_for_world(192)==48);
    assert(origin_for_world(-1)==-48&&origin_for_world(-192)==-48&&origin_for_world(-193)==-96);
    Store next;
    const auto id1=next.stage_id();
    auto* first=next.try_create(0,-12,12);
    assert(first&&id1==1&&first->origin_x==-48&&first->origin_z==0);
    auto* second=next.try_create(2,202,170);
    assert(second&&second->id==2&&second->dimension==2&&second->origin_x==48);
    unsigned reads=0;
    const auto colors=[&](int x,int z)->uint32_t{++reads;return (x&1)?uint32_t(z+0xffff00):0u;};
    assert(!Store::survey(*first,2,-12,36,120,colors)&&reads==0);
    assert(Store::survey(*first,0,-12,36,32,colors));
    assert(reads<=32);
    const auto copy=first->colors;
    assert(!Store::survey(*first,0,20000,20000,32,colors)&&first->colors==copy);
    assert(std::count(copy.begin(),copy.end(),0u)>0);
    std::stringstream file;assert(next.save(file));
    Store restored;assert(restored.open(file));
    assert(restored.find(id1)->colors==copy&&restored.find(2)->dimension==2&&restored.stage_id()==3);
    std::string truncated=file.str();truncated.pop_back();std::istringstream bad(truncated);
    assert(!restored.open(bad)&&restored.size()==2&&restored.find(1)->colors==copy);
    std::istringstream trailing(file.str()+"x");
    assert(!restored.open(trailing)&&restored.size()==2);
    for(unsigned i=2;i<max_maps;++i)assert(restored.try_create(0,100,100));
    assert(!restored.try_create(0,0,0)&&restored.stage_id()==0);
    std::array<Item_Stack,9> grid{};
    grid[7]={k_filled_survey_map,1};grid[7].survey_id=1;
    grid[5]={k_blank_survey_map,1};grid[0]={k_blank_survey_map,1};
    auto plan=Survey_Copy::plan(grid);
    assert(plan&&plan->source==7&&plan->blank==0);
    grid[0]={};plan=Survey_Copy::plan(grid);
    assert(plan&&plan->source==7&&plan->blank==5);
    grid[5].count=2;assert(!Survey_Copy::plan(grid));
    grid[5].count=1;grid[7].survey_id=0;assert(!Survey_Copy::plan(grid));
    grid[7].survey_id=1;grid[2]=grid[7];assert(!Survey_Copy::plan(grid));
    grid[2]={Block_Types::Paper,1};assert(!Survey_Copy::plan(grid));
    grid[2]={};grid[5].survey_id=2;assert(!Survey_Copy::plan(grid));
    Store charts;
    assert(charts.try_create(2,12,64));
    const auto chart_id=charts.stage_id();
    assert(!charts.try_create_landmark(chart_id+1,-193,-1)&&charts.stage_id()==chart_id);
    auto* chart=charts.try_create_landmark(chart_id,-193,-1);
    assert(chart&&(chart->landmark_world()==std::pair{-193,-1})&&chart->origin_x==-96&&chart->origin_z==-48);
    std::stringstream v2;
    assert(charts.save(v2)&&v2.str().starts_with("MAP2"));
    assert(restored.size()==max_maps&&restored.open(v2));
    assert(restored.size()==2&&!restored.find(1)->landmark_world());
    assert(restored.find(chart_id)->landmark_world()==chart->landmark_world());
    assert(restored.find(chart_id)->landmark_kind==Landmark_Kind::Ocean);
    std::stringstream legacy_again;assert(restored.save(legacy_again)&&legacy_again.str()==v2.str());
    auto* heathwatch=charts.try_create_landmark(charts.stage_id(),-212,191,Landmark_Kind::Heathwatch);
    assert(heathwatch&&(heathwatch->landmark_world()==std::pair{-212,191}));
    std::stringstream v3;assert(charts.save(v3)&&v3.str().starts_with("MAP3"));
    assert(restored.open(v3)&&restored.size()==3);
    assert(restored.find(chart_id)->landmark_kind==Landmark_Kind::Ocean);
    auto* reopened=restored.find(heathwatch->id);
    assert(reopened&&reopened->landmark_kind==Landmark_Kind::Heathwatch&&reopened->landmark_world()==heathwatch->landmark_world());
    auto malformed=v3.str();
    malformed[32]=2; // first map kind, unknown enumeration
    std::istringstream unknown(malformed);
    assert(!restored.open(unknown)&&restored.size()==3&&restored.find(heathwatch->id)==reopened);
    malformed[32]=1; // plain map cannot advertise a landmark kind
    std::istringstream wrong(malformed);
    assert(!restored.open(wrong)&&restored.size()==3);
}
