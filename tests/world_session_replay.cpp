#include "core/game/Game.h"
#include "core/game/World_Catalog.h"
#include "world/storage/Atomic_File.h"
#include <cassert>
#include <fstream>
#include <iostream>

namespace fs=std::filesystem;

int main() {
    Game game(800,600,"OptiCraft lifecycle replay");
    assert(game.initialize());
    std::string error;
    assert(game.create_world("Session Source","123",Game_Mode::Creative,"Classic","superflat","Plains",error));
    assert(game.is_world_loaded() && game.get_world_name()=="Session Source");
    const auto src=World_Catalog::world_path("session_source");
    const auto broken=World_Catalog::create_world("Broken Candidate","123",false,"Classic","superflat","Plains",error);
    assert(broken);
    const auto broken_root=World_Catalog::world_path(*broken);
    assert(Atomic_File::replace(broken_root/"bosses_superflat.txt",[](std::ostream& out){out<<"OC_BOSSES_2\nB broken\n";}));
    assert(!game.load_world(*broken));
    assert(game.is_world_loaded() && game.get_world_name()=="Session Source");
    World_Checkpoint another;
    assert(!another.open(src)); // источник по-прежнему держит блокировку
    std::cout<<"PASS: invalid candidate does not close the live world\n";

    const auto target=World_Catalog::create_world("Session Destination","456",false,"Classic","superflat","Plains",error);
    assert(target);
    const auto destination=World_Catalog::world_path(*target);
    assert(another.open(destination));
    assert(!game.load_world(*target));
    assert(game.is_world_loaded() && game.get_world_name()=="Session Source");
    another.close();
    std::cout<<"PASS: locked candidate leaves the live world available\n";

    assert(game.load_world(*target));
    assert(game.is_world_loaded() && game.get_world_name()=="Session Destination");
    assert(another.open(src)); // старый мир доступен только после успешной смены
    another.close();
    assert(!another.open(destination));
    assert(game.close_world() && !game.is_world_loaded());
    assert(another.open(destination));
    another.close();
    game.shutdown();
    std::cout<<"PASS: confirmed open, replacement and close transfer session ownership\n";
}
