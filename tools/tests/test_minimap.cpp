#include "hud/Minimap.h"
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
static void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
struct MinimapTestAccess {
 static void insert(Minimap& m){Minimap::Tile t;t.ready=true;t.pixels.fill(0x336699);t.accurate_pixels.fill(0x112233);t.heights.fill(64);t.light.fill(255);m.surface_[{0,0}]=t;m.tiles_dirty_=true;}
};
int main(){
 require(Minimap::floor_div(-1,32)==-1&&Minimap::floor_div(-32,32)==-1&&Minimap::floor_div(-33,32)==-2,"Negative coordinate division");
 auto p=Minimap::project({10,0},{1,0},true);require(std::abs(p.x)<.001f&&std::abs(p.y+10)<.001f,"East heading should point up");
 auto temp=std::filesystem::temp_directory_path()/"opticraft_minimap_waypoints_test.txt";std::filesystem::remove(temp);
 Minimap map;map.bind(temp,42);require(map.add_named({-33,65,20},"Home"),"Add named point");require(!map.add_named({0,0,0},"Home"),"Duplicate allowed");map.add_waypoint({1,2,3},true);map.add_waypoint({4,5,6},true);require(map.waypoints().size()==2,"Death marker not replaced");
 map.reset();map.bind(temp,42);require(map.find_named("Home")&&map.find_named("Death")->pos.x==4,"Persistence failed");require(map.rename_named("Home","Base"),"Rename failed");require(map.remove_named("Death"),"Remove failed");
 map.circle=true;map.rotating=true;map.list=true;std::vector<Minimap::Marker> entities{{{1,0,1},0x00ff00,{}},{{999,0,999},0xffffff,{}}};auto v=map.view({0,0,0},{1,0,0},entities);require(v.markers.size()==2&&v.pixels[0]==0&&v.waypoint_lines.size()==1,"Projection, clip or circle failed");
 require(map.edit_named("Base",[](auto& m){m.color=0x123456;m.global=false;m.group="Mining";m.symbol="B";}),"Edit failed");
 require(map.add_temporary({0,0,0},"Temp"),"Temporary failed");map.keep_deaths=true;map.add_waypoint({1,2,3},true);map.add_waypoint({4,5,6},true);require(map.find_named("Death 1"),"Death history failed");
 map.reset();map.bind(temp,42);auto* base=map.find_named("Base");require(base&&base->color==0x123456&&!base->global&&base->group=="Mining"&&base->symbol=="B"&&!map.find_named("Temp"),"Waypoint properties persistence failed");
 map.active_group="Mining";require(map.ordered_waypoints({0,0,0}).size()==1&&map.visible_waypoints({5000,0,5000}).empty(),"Local range or set failed");
 require(map.edit_named("Base",[](auto& m){m.shown=false;}),"Hide failed");require(map.visible_waypoints({0,0,0}).empty(),"Hidden waypoint visible");
 map.active_group="All";map.fair_play=true;auto fair=map.view({0,0,0},{0,0,-1},entities);require(fair.markers.size()==2,"Fair play radar leaked");
 require(map.set_option("size","3")&&map.size_setting==3&&!map.set_option("size","3x"),"Option parsing failed");
 MinimapTestAccess::insert(map);map.flush_tiles();map.reset();map.bind(temp,42);require(map.tile_count()==1,"Disk surface cache not recovered");
 map.circle=false;map.rotating=false;map.zoom=0;map.accurate_colors=true;auto saved=map.view({16,65,16},{0,0,-1},{});require(saved.pixels[24*48+24]==0x112233,"Saved texture colors differ");
 map.reset();map.bind(temp,43);require(map.waypoints().empty()&&map.tile_count()==0,"Other seed loaded stale map");std::filesystem::remove(temp);std::filesystem::remove(temp.string()+".tiles");
 std::cout<<"Minimap: negative coordinates, rotation, marker clipping, circle, persistence, naming, seed isolation PASS\n";
}
