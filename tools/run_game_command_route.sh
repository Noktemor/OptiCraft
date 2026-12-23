#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
python3 - "$root" "$tmp/game_command_route.cpp" <<'PY'
from pathlib import Path
import sys
src = Path(sys.argv[1]) / 'src/core/game'
content = (src / 'Game_Commands.cpp').read_text()
start = content.index('void Game::run_command(const std::string& line) {')
end = content.index('\n}\n', content.index('void Game::execute_owned_command(',start)) + 2
implementation = content[start:end]
content = (src / 'Game_Ticks.cpp').read_text()
start = content.index('    m_tick.add("frontend_world_commands"')
end = content.index('\n    });', start) + len('\n    });')
hook = content[start:end]
assert 'm_simulation_commands.take()' in hook
assert 'post_simulation_command(line,command=="tick")' in implementation
assert 'm_tick.events().emit(World_Command' not in implementation
source = r'''
#include "core/game/Tick.h"
#include "core/game/Simulation_Command_Inbox.h"
#include <algorithm>
#include <cctype>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#define LOG_INFO(x) ((void)0)
struct Game {
    Tick_Scheduler m_tick;
    Simulation_Command_Inbox m_simulation_commands;
    struct Session {
        bool requested=false;
        const Session& transition() const {return *this;}
        bool pending() const {return requested;}
    } m_world_session;
    std::vector<std::string> processed, feedback;
    Simulation_Command_Inbox::Post_Result post_simulation_command(std::string_view line,bool control=false) {
        return m_simulation_commands.post(m_simulation_commands.ticket(), line,control);
    }
    void push_chat_message(const std::string& s, bool = false) { feedback.push_back(s); }
    void run_command(const std::string& line);
    void execute_owned_command(const std::string& line);
    void process_tick_controls();
    void install_tick_systems();
};
bool execute_command(Game& game, const std::string& line, std::string& reply) {
    game.processed.push_back(line);
    if (line=="request transition") game.m_world_session.requested=true;
    if (line == "dimension switch") {
        game.m_simulation_commands.reset_world();
        game.m_tick.reset();
    }
    reply="ok";
    return true;
}
'''
source += implementation + '\n'
source += 'void Game::install_tick_systems() {\n'
source += 'using Phase = Tick_Phase;\n' + hook + '\n'
source += '''m_tick.add("physics", Phase::Physics, 0, [this](float){ processed.push_back("<physics>"); });
}
int main() {
    int total=0, pass=0;
    auto check=[&](const char* name, bool ok) { ++total; pass+=ok; std::cout << (ok?"PASS ":"FAIL ") << name << '\\n'; };
    Game game;game.install_tick_systems();
    game.run_command("TIME set 100");
    check("Game queues normal console command", game.processed.empty() && game.m_simulation_commands.pending()==1);
    check("Game dispatches command in Input phase before physics",game.m_tick.run_frame(Tick::STEP)==1 &&
        game.processed==std::vector<std::string>({"TIME set 100","<physics>"}));
    game.run_command("tick");
    check("special tick command is queued without touching scheduler",game.processed.size()==2&&game.m_simulation_commands.pending()==1);
    game.process_tick_controls();
    check("owner drains tick command without a tick",game.processed.size()==3&&game.processed.back()=="tick");
    game.run_command("first");game.run_command("second");
    game.m_tick.run_frame(Tick::STEP);
    check("Game FIFO order",game.processed[3]=="first"&&game.processed[4]=="second"&&game.processed[5]=="<physics>");
    game.run_command("dimension switch");game.run_command("must not enter new world");
    game.m_tick.run_frame(Tick::STEP);
    check("Game world switch rejects already taken old commands",game.processed.back()=="dimension switch"&&game.m_simulation_commands.pending()==0);
    // Current scheduler was reset mid-tick; new tick should accept next-world commands.
    game.run_command("next world");
    game.m_tick.run_frame(Tick::STEP);
    check("new world commands still execute",game.processed.back()=="<physics>"&&game.processed[game.processed.size()-2]=="next world");
    Game moving; moving.install_tick_systems();
    moving.run_command("request transition");
    moving.run_command("setblock 0 64 0 stone");
    moving.m_tick.run_frame(Tick::STEP);
    check("transition cancels following setblock",moving.processed==std::vector<std::string>({"request transition","<physics>"}) &&
        moving.feedback.size()==2 && moving.feedback.back().find("cancelled")!=std::string::npos);
    Game many; many.install_tick_systems();
    for (int i=0;i<100;++i) many.run_command("cmd:"+std::to_string(i));
    many.m_tick.run_frame(Tick::STEP);
    check("Game processes at most 64 commands per tick",many.m_simulation_commands.pending()==36);
    many.m_tick.run_frame(Tick::STEP);
    check("Game eventually completes remaining batch",many.m_simulation_commands.pending()==0 && many.processed.size()==102);
    Game full;full.install_tick_systems();
    auto t=full.m_simulation_commands.ticket();
    for (int i=0;i<4096;++i) (void)full.m_simulation_commands.post(t,"x");
    full.run_command("overflow command");
    check("Game reports queue overflow explicitly",full.feedback.size()==1&&full.feedback.back().find("queue full")!=std::string::npos);
    full.run_command(std::string(1025,'z'));
    check("Game rejects excessive input length explicitly",full.feedback.size()==2&&full.feedback.back().find("too long")!=std::string::npos);
    Game controls;controls.install_tick_systems();controls.m_tick.set_speed(0.f);
    controls.run_command("ordinary");controls.run_command("TICK speed 1");
    controls.process_tick_controls();
    check("controls work at zero speed without executing gameplay commands",controls.processed==std::vector<std::string>({"TICK speed 1"})&&controls.m_simulation_commands.pending()==1);
    controls.run_command("tick speed 2");controls.m_simulation_commands.reset_world();controls.process_tick_controls();
    check("world reset cancels scheduler controls",controls.processed.size()==1&&controls.m_simulation_commands.pending()==0);
    full.run_command("tick speed 1");full.process_tick_controls();
    check("full gameplay queue cannot starve speed control",full.processed==std::vector<std::string>({"tick speed 1"})&&full.m_simulation_commands.pending()==4096);
    auto ct=full.m_simulation_commands.ticket();bool accepted=true;
    for(std::size_t i=0;i<Simulation_Command_Inbox::k_control_capacity;++i)accepted&=full.m_simulation_commands.post(ct,"tick speed 2",true)==Simulation_Command_Inbox::Post_Result::Accepted;
    check("control lane is separately bounded",accepted&&full.m_simulation_commands.post(ct,"tick speed 3",true)==Simulation_Command_Inbox::Post_Result::Queue_Full);
    std::cout << "RESULT " << pass << '/' << total << '\\n';
    return pass==total?0:1;
}
'''
Path(sys.argv[2]).write_text(source)
PY
"${CXX:-g++}" -std=c++20 -O2 -pthread -I"$root/src" \
    "$tmp/game_command_route.cpp" "$root/src/core/game/Tick.cpp" -o "$tmp/check"
timeout 25s "$tmp/check"
