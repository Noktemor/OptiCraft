#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Compile the real combat damage delivery function against minimal owner stubs."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile
import zipfile

root=Path(__file__).resolve().parents[1]
relative='OptiCraft/src/core/game/Game.cpp'
if len(sys.argv)>1:
    with zipfile.ZipFile(sys.argv[1]) as source:
        text=read_game_sources(root, source)
else:
    text=read_game_sources(Path(__file__).resolve().parents[1])
fn=text.split('void Game::apply_combat_damage(',1)[1].split('\n}\n',1)[0]+'\n}\n'
with tempfile.TemporaryDirectory() as d:
    d=Path(d)
    cpp=d/'test.cpp'
    cpp.write_text(r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <cstdlib>
#include <optional>
#include <string>
#include "world/enchanting/Armor_Wards.h"
#define LOG_INFO(...) ((void)0)
namespace Config {constexpr int armor_points_cap=20;constexpr float armor_points_divisor=25.f;}
namespace glm {struct vec3 {vec3()=default;explicit vec3(int) {}};}
namespace Audio {enum class Sound {Hurt,ToolBreak,Metal};}
enum class Game_Mode {Creative,Survival};
enum class Block_Types { Air, Banded_Shield };
namespace Shield_Banner {constexpr bool shield(Block_Types t){return t==Block_Types::Banded_Shield;}}
enum class Status_Effect {Slowness,Hunger,Poison,Instant_Damage,Fire_Resistance};
enum class Melee_Affliction {None,Dune_Hunger,Mine_Poison,Zombie_Fire};
struct Potion_Info {Status_Effect effect=Status_Effect::Slowness;float duration=0;int amplifier=0;
    constexpr bool instant()const{return effect==Status_Effect::Instant_Damage;}};
constexpr int instant_health_delta(Potion_Info p){return p.instant()?-6:0;}
namespace Rime_Archer{constexpr float slow_seconds=6.f;}
namespace Dune_Worn {template<class...T> bool hunger_landed(T...){return false;} constexpr float hunger_seconds=4.f;}
namespace Mine_Spinner {template<class...T> bool poison_landed(T...){return false;} constexpr float poison_seconds(int){return 4.f;}}
namespace Advancements {enum class Id {Guard};}
struct Shield_Guard {
    enum class Hand {Off};
    static constexpr unsigned axe_disable_ticks=100;
    bool enabled=false;unsigned disabled=0;
    unsigned disabled_ticks()const{return disabled;}
    bool blocks(glm::vec3, glm::vec3)const{return enabled;}
    bool active()const{return enabled;}
    Hand hand()const{return Hand::Off;}
    static int wear(int raw){return raw;}
    void reset(){enabled=false;}
    void disable(){enabled=false;disabled=axe_disable_ticks;}
};
struct Player {
    int health=20;
    struct Effects {void apply(Status_Effect,float,int){} bool has(Status_Effect)const{return false;}};
    Effects active_effects;
    Effects& effects(){return active_effects;}
    int get_health()const{return health;}
    int absorption_health()const{return 0;}
    bool is_alive()const{return health>0;}
    void take_damage(int d){health=std::max(0,health-d);}
    void heal(int d){health+=d;}
    glm::vec3 get_position()const{return {}; }
};
struct Inventory {
    int wear=0,shield_wear=0,ward=0;
    int armor_points()const{return 0;}
    int total_enchant_protection()const{return 0;}
    int armor_ward_points(Armor_Wards::Source s)const{return s==Armor_Wards::Source::Projectile?ward:0;}
    struct Stack {Block_Types type=Block_Types::Air;};
    Stack offhand()const{return {Block_Types::Banded_Shield};}
    Block_Types get_selected_block()const{return Block_Types::Air;}
    bool damage_offhand(int n){shield_wear+=n;return false;}
    bool damage_selected_tool(int){return false;}
    void damage_armor(int n){wear+=n;}
    struct Worn{int rank=0;int slot=0;};
    std::optional<Worn> strongest_bristle_ward()const{return {};}
    void wear_bristle_ward(int){}
    int strongest_heat_ward()const{return 0;}
};
namespace Bristle_Ward{template<class...T> bool contact_accepted(T...){return false;}constexpr int extra_wear=2;}
struct FakeTick {std::uint64_t current_tick()const{return 0;}};
struct FakeGate {bool ready(std::uint64_t)const{return false;}void commit(std::uint64_t){}};
namespace Zombie_Fire_Contact {template<class...T>bool landed(T...){return false;}}
struct FakeBurn{void ignite_strike(int){}int remaining()const{return 0;}};
namespace World_Game_Rules{enum class Rule{Mob_Loot};}
struct Mob_Result{unsigned hunted_species=0;};
struct FakeMobs {int recoils=0; bool shield_recoil(std::uint64_t id,glm::vec3){if(!id)return false;++recoils;return true;}bool focus_pet_target(std::uint64_t,bool){return false;}struct Result{float before=0,after=0;bool killed=false;unsigned hunted=0;};
    std::optional<Result> retaliate_body_melee(std::uint64_t,int,glm::vec3,int&,bool){return {};}};
struct Mixer {
    int sounds=0;
    void play(Audio::Sound,glm::vec3,float,int,bool){++sounds;}
};
struct Game {
    FakeBurn m_player_burn;
    bool game_rule(World_Game_Rules::Rule)const{return true;}
    void apply_mob_result(Mob_Result){}
    int get_difficulty()const{return 1;}
    Game_Mode m_game_mode=Game_Mode::Creative;
    bool m_spectator=false;
    Player p;
    Inventory inv;
    Mixer m_audio;
    Player* m_player_ptr=&p;
    Inventory* m_inventory_ptr=&inv;
    Shield_Guard m_shield_guard;
    struct Actions { Shield_Guard guard; Shield_Guard& shield(){return guard;} void reset_shield(){guard.reset();}
       void disable_shield_by_axe(){guard.disable();} } m_player_actions;
    FakeTick m_tick;FakeGate m_bristle_ward_gate;FakeMobs m_mobs;int drops=0;int* m_dropped_items_ptr=&drops;
    glm::vec3 tick_look_front()const{return glm::vec3(0);}
    void award_advancement(Advancements::Id){}
    void apply_combat_damage(int,std::optional<glm::vec3> = {},std::optional<Potion_Info> = {},
                             Melee_Affliction = Melee_Affliction::None,bool = false,bool = false,std::uint64_t=0,bool=false,std::uint64_t=0);
};
void Game::apply_combat_damage('''+fn+r'''
int main(){
    Game g;int passed=0,total=0;
    const auto check=[&](bool ok,const char* label){
        ++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';
    };
    for(int i=0;i<24;++i)g.apply_combat_damage(5);
    check(g.p.health==20,"creative stays alive through repeated boss hits");
    check(g.inv.wear==0&&g.m_audio.sounds==0,"ignored combat cannot wear armor or play hurt audio");
    g.p.health=20;g.inv.wear=0;g.m_audio.sounds=0;
    g.m_game_mode=Game_Mode::Survival;g.m_spectator=true;g.apply_combat_damage(5);
    check(g.p.health==20&&g.inv.wear==0,"spectator rejects combat even with survival mode");
    g.p.health=20;g.inv.wear=0;g.m_audio.sounds=0;
    g.m_spectator=false;g.apply_combat_damage(5);
    check(g.p.health==15&&g.inv.wear==1&&g.m_audio.sounds==1,"survival retains combat effects");
    g.apply_combat_damage(0);
    check(g.p.health==15&&g.inv.wear==1,"invalid damage still ignored");
    g.inv.ward=20;g.p.health=20;g.apply_combat_damage(5);
    check(g.p.health==15,"unmarked hit ignores projectile ward");
    g.p.health=20;g.apply_combat_damage(5,glm::vec3(0),{},Melee_Affliction::None,false,true);
    check(g.p.health==19,"physical projectile is scaled");
    g.p.health=20;g.apply_combat_damage(5,glm::vec3(0),Potion_Info{Status_Effect::Instant_Damage,0,0},Melee_Affliction::None,false,true);
    check(g.p.health==13,"separate magic damage is not scaled");
    g.p.health=20;g.inv.wear=0;g.m_player_actions.guard.enabled=true;
    g.apply_combat_damage(5,glm::vec3(0),{},Melee_Affliction::None,false,true);
    check(g.p.health==20&&g.inv.shield_wear==5&&g.inv.wear==0&&g.m_mobs.recoils==0,"shield blocks first and wears according to raw hit");
    g.apply_combat_damage(6,glm::vec3(0),{},Melee_Affliction::None,false,false,1,true);
    check(g.p.health==20&&g.inv.shield_wear==11&&g.m_player_actions.guard.disabled_ticks()==100&&g.m_mobs.recoils==1,"first frontal axe block disables shield after absorbing the strike");
    g.apply_combat_damage(6,glm::vec3(0),{},Melee_Affliction::None,false,false,1,true);
    check(g.p.health==14&&g.inv.shield_wear==11&&g.inv.wear==1&&g.m_mobs.recoils==1,"next axe bypasses disabled shield and wears armor normally");
    std::cout<<"RESULT "<<passed<<"/"<<total<<'\n';return passed!=total;
}
''')
    binary=d/'test'
    subprocess.run([os.getenv('CXX','g++'),'-std=c++20','-O2','-I',str(root/'src'),str(cpp),'-o',str(binary)],check=True)
    raise SystemExit(subprocess.run([str(binary)],check=False).returncode)
