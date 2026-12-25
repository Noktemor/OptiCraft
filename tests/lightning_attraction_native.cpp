#include "core/game/Lightning_Attraction.h"
#include <array>
#include <iostream>
#include <cassert>
using namespace Lightning_Attraction;
using B=Block_Types;
struct Piece{B type=B::Air;int count=0;bool is_empty()const{return count<=0||type==B::Air;}};
int main(){
    static_assert(damage_for(0)==5&&damage_for(1)==7&&damage_for(2)==9&&damage_for(3)==11&&damage_for(4)==13&&damage_for(9)==13);
    for(auto b:{B::Iron_Helmet,B::Iron_Chestplate,B::Iron_Leggings,B::Iron_Boots}){
        std::array<Piece,4> gear{};gear[2]={b,1};assert(wears_iron(gear)&&iron_count(gear)==1);gear[2].count=0;assert(!wears_iron(gear));
    }
    std::array<Piece,4> gear{{{B::Leather_Helmet,1},{B::Iron_Ingot,1},{B::Air,0},{B::Stone,1}}};
    assert(!wears_iron(gear));
    assert(!iron_piece(B::Gold_Helmet)&&!iron_piece(B::Diamond_Helmet)&&!iron_piece(B::Banded_Shield));
    gear={{{B::Iron_Helmet,1},{B::Iron_Chestplate,1},{B::Iron_Leggings,1},{B::Iron_Boots,1}}};
    assert(iron_count(gear)==4&&damage_for(iron_count(gear))==13);
    glm::vec3 player(0);
    assert(in_range(Kind::Knight,{16,0,0},player)&&!in_range(Kind::Knight,{16.01f,0,0},player));
    assert(in_range(Kind::Hostile,{48,0,0},player)&&!in_range(Kind::Horse,{48.01f,0,0},player));
    std::optional<Candidate> c;
    consider(c,{Kind::Player,0,{0,2,0},1});consider(c,{Kind::Hostile,3,{3,2,0},.5f});
    assert(c->kind==Kind::Hostile);
    consider(c,{Kind::Knight,9,{8,5,0},100});assert(c->kind==Kind::Knight);
    consider(c,{Kind::Player,0,{0,2,0},0});assert(c->kind==Kind::Knight);
    consider(c,{Kind::Knight,7,{5,5,0},50});assert(c->index==7);
    consider(c,{Kind::Knight,5,{5,5,0},50});assert(c->index==5);
    assert(in_range(Kind::Golem,{48,0,0},player)&&!in_range(Kind::Golem,{48.01f,0,0},player));
    consider(c,{Kind::Golem,0,{0,2,0},0,4});assert(c->kind==Kind::Knight);
    c.reset();consider(c,{Kind::Golem,2,{1,2,0},.1f,4});consider(c,{Kind::Player,0,{0,2,0},.5f,1});
    assert(c->kind==Kind::Golem&&damage_for(c->iron_pieces)==13);
    c.reset();consider(c,{Kind::Horse,1,{2,2,0},3});consider(c,{Kind::Player,0,{0,2,0},3});assert(c->kind==Kind::Player);
    std::cout<<"PASS 5/7/9/11/13 HP electric damage, single iron piece, non-armor exclusion, radius, conductor selection, knight outranks even closer iron and deterministic ties.\n";
}
