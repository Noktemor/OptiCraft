#!/usr/bin/env python3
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
        text=source.read(relative).decode()
else:
    text=(root/'src/core/game/Game.cpp').read_text()
fn=text.split('void Game::apply_combat_damage(',1)[1].split('\nPlayer_Visual_Pose',1)[0]
with tempfile.TemporaryDirectory() as d:
    d=Path(d)
    cpp=d/'test.cpp'
    cpp.write_text(r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
namespace Config {constexpr int armor_points_cap=20;constexpr float armor_points_divisor=25.f;}
namespace glm {struct vec3 {explicit vec3(int) {}};}
namespace Audio {enum class Sound {Hurt};}
enum class Game_Mode {Creative,Survival};
struct Player {
    int health=20;
    bool is_alive()const{return health>0;}
    void take_damage(int d){health=std::max(0,health-d);}
};
struct Inventory {
    int wear=0;
    int armor_points()const{return 0;}
    int total_enchant_protection()const{return 0;}
    void damage_armor(int n){wear+=n;}
};
struct Mixer {
    int sounds=0;
    void play(Audio::Sound,glm::vec3,float,int,bool){++sounds;}
};
struct Game {
    Game_Mode m_game_mode=Game_Mode::Creative;
    bool m_spectator=false;
    Player p;
    Inventory inv;
    Mixer m_audio;
    Player* m_player_ptr=&p;
    Inventory* m_inventory_ptr=&inv;
    void apply_combat_damage(int);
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
    std::cout<<"RESULT "<<passed<<"/"<<total<<'\n';return passed!=total;
}
''')
    binary=d/'test'
    subprocess.run([os.getenv('CXX','g++'),'-std=c++20','-O2',str(cpp),'-o',str(binary)],check=True)
    raise SystemExit(subprocess.run([str(binary)],check=False).returncode)
