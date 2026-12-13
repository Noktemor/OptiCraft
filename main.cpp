#include "core/game/Game.h"
#include "utils/logging/Logger.h"
#include "utils/configs/Config_Window.h"
#include "tools/Worldgen_Cube_Bench.h"
#include <string_view>


int main(int argc,char** argv) {
    // Headless diagnostic. Never opens or writes a world save.
    if(argc>1 && std::string_view(argv[1])=="--bench-worldgen")
        return run_worldgen_cube_bench(argc-1,argv+1);
    Game game(
        Config::default_window_width,
        Config::default_window_height,
        Config::default_window_title
    );

    if (!game.initialize()) {
        LOG_ERROR("Failed to initialize game");
        return 1;
    }

    game.run();

    LOG_INFO("OptiCraft exited");
    return 0;
}