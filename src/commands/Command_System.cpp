#include "utils/configs/Config_World.h"
#include "commands/Command_System.h"
#include "commands/Copper_Block_State.h"

#include "core/game/Game.h"
#include "world/blocks/Block_Types.h"
#include "world/dimensions/Dimension.h"

#include <cstdint>
#include <charconv>
#include <cstdlib>
#include <random>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>
#include <iomanip>

namespace {

// ---------------------------------------------------------------------------
//  Разбор строки
// ---------------------------------------------------------------------------
std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::vector<std::string> tokenize(const std::string& input) {
    std::vector<std::string> tokens;
    std::istringstream stream(input);
    std::string word;
    while (stream >> word) tokens.push_back(word);
    return tokens;
}

// Имя блока -> ключ для сравнения: нижний регистр, пробелы -> '_' ("Oak Log" == "oak_log").
std::string block_key(const std::string& name) {
    std::string key = to_lower(name);
    std::replace(key.begin(), key.end(), ' ', '_');
    return key;
}

// Ищет блок по имени ("oak_log", "Oak Log") или по числовому id. Air находится только
// при allow_air. Пустые имена — свободные слоты реестра, их пропускаем.
bool find_block(const std::string& text, bool allow_air, Block_Types& out) {
    const Block_Registry& registry = Block_Registry::get_instance();

    // Числовой id
    if (!text.empty() && std::all_of(text.begin(), text.end(),
                                     [](unsigned char c) { return std::isdigit(c) != 0; })) {
        const int id = std::atoi(text.c_str());
        if (id < 0 || id >= static_cast<int>(k_max_block_types)) return false;
        const Block_ID block_id = static_cast<Block_ID>(id);
        if (block_id == 0) { out = Block_Types::Air; return allow_air; }
        if (registry.get_properties(block_id).name.empty()) return false;
        out = static_cast<Block_Types>(block_id);
        return true;
    }

    const std::string wanted = block_key(text);
    for (size_t raw_id = 0; raw_id < Block_Registry::get_instance().id_capacity(); ++raw_id) {
        const Block_ID id = static_cast<Block_ID>(raw_id);
        const std::string& name = registry.get_properties(id).name;
        if (name.empty()) continue;
        if (block_key(name) != wanted) continue;
        if (id == 0 && !allow_air) return false;
        out = static_cast<Block_Types>(id);
        return true;
    }
    return false;
}

// '~' и '~<смещение>' — относительно текущей позиции (как в Minecraft).
bool parse_coord(const std::string& token, float base, float& out) {
    if (token.empty()) return false;
    try {
        size_t used = 0;
        if (token[0] == '~') {
            const float offset = (token.size() == 1) ? 0.0f : std::stof(token.substr(1), &used);
            if (token.size() > 1 && used != token.size() - 1) return false;
            out = base + offset;
        } else {
            out = std::stof(token, &used);
            if (used != token.size()) return false;
        }
        return std::isfinite(out);
    } catch (...) {
        return false;
    }
}

bool parse_int(const std::string& token, int& out) {
    try {
        size_t used = 0;
        out = std::stoi(token, &used);
        return used == token.size();
    } catch (...) {
        return false;
    }
}

// Склейка токенов с индекса from: "snowy", "mountains" -> "snowy mountains"
std::string join(const std::vector<std::string>& tokens, size_t from) {
    std::string out;
    for (size_t i = from; i < tokens.size(); ++i) {
        if (i > from) out += ' ';
        out += tokens[i];
    }
    return out;
}

std::string fmt_coord(float v) { return std::to_string(static_cast<int>(std::floor(v))); }

struct Command_Info {
    const char* name;
    const char* usage;
    const char* description;
};

// Шрифт HUD — только латиница, поэтому и справка на английском.
const Command_Info k_commands[] = {
    {"waypoint", "/waypoint <add|temp|at|move|remove|rename|hide|global|color|symbol|group|set|dimension|share|tp|list> [name]", "Manage map points; quote names with spaces"},
    {"minimap", "/minimap <setting> <value>", "Configure minimap (F8)"},
    {"expedition", "/expedition [start|status|mark|report|abandon]", "Signal Crypts contracts"},
    {"atlas", "/atlas [list [page]|latest|info <id>|mark <id>]", "Expedition journal and map markers"},
    {"volume", "/volume [0-100]", "Master sound volume"},
    {"help",        "/help [command]",                              "List commands"},
    {"tp",          "/tp <x> <y> <z>",                              "Teleport (~ = relative)"},
    {"tpbiome",     "/tpbiome <biome>",                             "Teleport to nearest biome"},
    {"locatebiome", "/locatebiome <biome>",                         "Print coords of nearest biome"},
    {"time",        "/time set <day|noon|night|midnight|ticks>",    "Set time of day (also: add, query)"},
    {"weather",     "/weather <clear|cloudy|rain|thunder|query>", "Change the current weather"},
    {"tick",        "/tick speed <multiplier>",                    "Change simulation speed"},
    {"killall",     "/killall",                                     "Kill all mobs"},
    {"kill",        "/kill",                                        "Kill yourself (respawn)"},
    {"spawn",       "/spawn",                                       "Teleport to world spawn"},
    {"gamerule",    "/gamerule [rule] [value]",                 "View or change world rules"},
    {"difficulty",  "/difficulty [peaceful|easy|normal|hard]",           "Change difficulty"},
    {"gamemode",    "/gamemode <creative|survival>",                "Change game mode"},
    {"fly",         "/fly",                                         "Toggle flying"},
    {"give",        "/give <block> [count]",                        "Give item (Survival)"},
    {"testforblock", "/testforblock <x> <y> <z> <block>", "Check a loaded block (~ ok)"},
    {"setblock",    "/setblock <x> <y> <z> <block>",                "Place a block (~ ok)"},
    {"summon",      "/summon <pig|horse|storm_horse|cow|sheep|chicken|zombie|young_zombie|dune_worn|skeleton|rime_archer|spider|spore_crawler|rift_scarab|witch|slime|fish|jellyfish|dolphin|squid|turtle|axolotl|cat|dog|rabbit|giant_jellyfish|slime_jellyfish|emberback|bloodroot_fang|azure_phantom|echo_wailer|basalt_hopper|ashen_wolf|dappled_ocelot|crested_whistler|sporeback|bat|llama> [count]", "Spawn mobs near you"},
    {"breed",       "/breed <pig|cow|sheep|horse|chicken>",                 "Make all adult animals of a kind ready to breed"},
    {"clear",       "/clear",                                       "Remove dropped items"},
    {"enchant",     "/enchant durability <1-3>",                    "Enchant held tool/armor (durability)"},
    {"boss",        "/boss <knight|colossus|stalker|moon_princess|sun_princess>", "Summon a boss"},
    {"dungeon",     "/dungeon [seed]",                              "Build a connected dungeon complex (seed)"},
    {"mine",        "/mine [seed]",                                 "Build an abandoned mine with two levels (seed)"},
    {"temple",      "/temple [seed]",                               "Build a ceremonial stone sanctuary (seed)"},
    {"ruin",        "/ruin [seed]",                                 "Build a ruined temple complex (seed)"},
    {"ocean",       "/ocean [seed]",                                "Build a sunken observatory (seed)"},
    {"oceanruin",   "/oceanruin [seed]",                            "Build a drowned ruins complex (seed)"},
    {"fortress",    "/fortress [seed]",                             "Build a multi-level fortress (seed)"},
    {"fallenfortress", "/fallenfortress [seed]",                     "Build a ruined fortress (seed)"},
    {"portal",      "/portal <dimension|build nether|build rift|ignite|status>", "Travel, build or ignite a portal"},
};

const Command_Info* find_info(const std::string& name) {
    for (const Command_Info& info : k_commands) {
        if (name == info.name) return &info;
    }
    return nullptr;
}

const char* const k_biome_hints[] = {
    "ocean", "shallow_water", "beach", "plains", "forest", "birch_forest", "taiga", "jungle",
    "savanna", "desert", "stone_desert", "steppe", "tundra", "ice_fields", "mountains",
    "high_mountains", "plateau", "slime", "solar", "sky", "underground", "deep_underground",
    "flooded_underground"
};

} // namespace

// ---------------------------------------------------------------------------
//  Исполнение
// ---------------------------------------------------------------------------
bool execute_command(Game& game, const std::string& input, std::string& reply) {
    std::vector<std::string> args = tokenize(input);
    if (args.empty()) { reply.clear(); return false; }

    // Имя команды и режимы/ключевые слова — без учёта регистра; имена блоков сравниваются
    // через block_key, координаты регистра не имеют.
    const std::string cmd = to_lower(args[0]);
    if(game.death_return_pending()&&cmd!="help"&&cmd!="?"&&cmd!="volume"&&cmd!="save"){
        reply="Waiting for return to the Overworld";return false;
    }
    if(game.is_hardcore()){
        const auto sub=args.size()>1?to_lower(args[1]):std::string{};
        const bool permitted=cmd=="help"||cmd=="?"||cmd=="volume"||cmd=="minimap"||cmd=="atlas"||
            cmd=="expedition"||(cmd=="waypoint"&&sub!="tp")||cmd=="gamemode"||cmd=="gm"||cmd=="difficulty"||
            (cmd=="gamerule"&&args.size()<=2)||(cmd=="time"&&sub=="query")||(cmd=="weather"&&sub=="query")||
            cmd=="testforblock"||(cmd=="kill"&&std::getenv("OPTICRAFT_CMDFILE"));
        if(!permitted){reply="Cheats are disabled in Hardcore";return false;}
    }


    if(cmd=="volume"){
        if(args.size()>2){reply="Usage: /volume [0-100]";return false;}
        if(args.size()==2){int v=0;if(!parse_int(args[1],v)||v<0||v>100){reply="Volume must be 0-100";return false;}game.set_audio_volume(float(v)/100.f);game.save_settings();}
        reply="Volume: "+std::to_string(int(std::lround(game.audio_volume()*100.f)))+"%"+(game.audio_available()?"":" (audio device unavailable)");return true;
    }

    // --- /help -------------------------------------------------------------
    if (cmd == "help" || cmd == "?") {
        if (args.size() >= 2) {
            if (const Command_Info* info = find_info(to_lower(args[1]))) {
                reply = std::string(info->usage) + "\n" + info->description;
                return true;
            }
            reply = "Unknown command: " + args[1];
            return false;
        }
        reply = "Commands (T or / opens chat, TAB completes):";
        for (const Command_Info& info : k_commands) {
            reply += std::string("\n") + info.usage;
        }
        return true;
    }

    if(cmd=="expedition"){
        const auto sub=args.size()>1?to_lower(args[1]):"status";
        if(args.size()>2||(sub!="start"&&sub!="status"&&sub!="mark"&&sub!="report"&&sub!="abandon")){
            reply="Usage: /expedition [start|status|mark|report|abandon]";
            return false;
        }
        return game.crypt_command(sub,reply);
    }
    if(cmd=="atlas"){
        const std::string sub=args.size()>1?to_lower(args[1]):"list";
        std::size_t number=1;
        if(args.size()==3) {
            const auto& token=args[2];
            const auto parsed=std::from_chars(token.data(),token.data()+token.size(),number);
            if(parsed.ec!=std::errc{} || parsed.ptr!=token.data()+token.size() || !number)
                {reply="Use a positive atlas number.";return false;}
        }
        if ((sub=="list" && args.size()<=3) || (sub=="latest" && args.size()==2) ||
            ((sub=="info" || sub=="mark") && args.size()==3))
            return game.expedition_command(sub,number,reply);
        reply="Usage: /atlas [list [page]|latest|info <id>|mark <id>]";
        return false;
    }
    if(cmd=="minimap"){
        auto& map=game.minimap_for_commands();if(args.size()==3&&map.set_option(to_lower(args[1]),args[2])){game.save_settings();reply="Minimap setting updated";return true;}reply="Use F8 for settings or /minimap <setting> <value>";return false;
    }
    if(cmd=="waypoint"){
        {std::istringstream in(input);args.clear();std::string t;while(in>>std::quoted(t))args.push_back(t);}
        auto& map=game.minimap_for_commands();
        if(args.size()<2){reply="Usage: /waypoint <add|remove|rename|tp|list> [name]";return false;}
        const auto sub=to_lower(args[1]);const auto name=join(args,2);
        if(sub=="list"){reply="Waypoints:";for(auto* m:map.ordered_waypoints(game.get_player_position())){reply+="\n"+m->name+" ["+m->group+"]";if(map.coordinates)reply+=" ("+fmt_coord(m->pos.x)+", "+fmt_coord(m->pos.y)+", "+fmt_coord(m->pos.z)+")";}return true;}
        if(sub=="dimension"){std::vector<Minimap::Marker> points;if(!game.minimap_dimension_waypoints(name,points)){reply="Unknown dimension";return false;}reply="Waypoints in "+name+":";for(const auto& m:points){reply+="\n"+m.name+" ["+m.group+"]";if(map.coordinates)reply+=" ("+fmt_coord(m.pos.x)+", "+fmt_coord(m.pos.y)+", "+fmt_coord(m.pos.z)+")";}return true;}
        if(sub=="share"){auto* m=map.find_named(name);if(!m){reply="Waypoint not found";return false;}if(!map.coordinates){reply="Coordinates are hidden";return false;}reply="Waypoint "+m->name+": "+fmt_coord(m->pos.x)+" "+fmt_coord(m->pos.y)+" "+fmt_coord(m->pos.z);return true;}
        if(sub=="temp"){bool ok=map.add_temporary(game.get_player_position(),name);reply=ok?"Temporary point added":"Invalid waypoint";return ok;}
        if(sub=="set"){map.active_group=name.empty()?"All":name;reply="Active set: "+map.active_group;return true;}
        if((sub=="at"||sub=="move")&&args.size()>=6){glm::vec3 pos=game.get_player_position(),target;bool valid=parse_coord(args[2],pos.x,target.x)&&parse_coord(args[3],pos.y,target.y)&&parse_coord(args[4],pos.z,target.z)&&glm::all(glm::lessThanEqual(glm::abs(target),glm::vec3(100000000.f)));bool ok=valid&&(sub=="at"?map.add_named(target,join(args,5)):map.edit_named(join(args,5),[&](auto& m){m.pos=target;}));reply=ok?"Waypoint saved":"Invalid coordinates or waypoint";return ok;}
        if(sub=="hide"||sub=="global"){bool ok=map.edit_named(name,[&](auto& m){if(sub=="hide")m.shown=!m.shown;else m.global=!m.global;});reply=ok?"Waypoint updated":"Waypoint not found";return ok;}
        if((sub=="color"||sub=="symbol"||sub=="group")&&args.size()>=4){uint32_t rgb=0; if(sub=="color"){try{size_t n;auto str=args[2];if(str.starts_with('#'))str.erase(0,1);if(str.size()!=6)throw std::runtime_error("color");rgb=uint32_t(std::stoul(str,&n,16));if(n!=6)throw std::runtime_error("color");}catch(...){reply="Use six hex digits (RRGGBB)";return false;}}bool ok=map.edit_named(join(args,3),[&](auto& m){if(sub=="color")m.color=rgb;else if(sub=="symbol")m.symbol=args[2];else m.group=args[2];});reply=ok?"Waypoint updated":"Invalid waypoint or property";return ok;}
        if(sub=="add"){bool ok=map.add_named(game.get_player_position(),name);reply=ok?"Waypoint added: "+name:"Invalid, duplicate or full waypoint name";return ok;}
        if(sub=="remove"){bool ok=map.remove_named(name);reply=ok?"Waypoint removed":"Waypoint not found";return ok;}
        if(sub=="rename"&&args.size()>=4){bool ok=map.rename_named(args[2],join(args,3));reply=ok?"Waypoint renamed":"Waypoint rename failed";return ok;}
        if(sub=="tp"){auto* m=map.find_named(name);if(!m){reply="Waypoint not found";return false;}if(game.get_game_mode()!=Game_Mode::Creative){reply="Waypoint teleport requires Creative";return false;}game.teleport_player(m->pos);reply="Teleported to "+name;return true;}
        reply="Usage: /waypoint <add|remove|rename|tp|list> [name]";return false;
    }

    // --- /tp ---------------------------------------------------------------
    if (cmd == "tp" || cmd == "teleport") {
        if (args.size() != 4) { reply = "Usage: /tp <x> <y> <z>  (~ = relative)"; return false; }
        const glm::vec3 base = game.get_player_position();
        glm::vec3 target;
        if (!parse_coord(args[1], base.x, target.x) ||
            !parse_coord(args[2], base.y, target.y) ||
            !parse_coord(args[3], base.z, target.z)) {
            reply = "Invalid coordinates";
            return false;
        }
        if (target.y < static_cast<float>(Config::world_min_y) ||
            target.y > static_cast<float>(Config::world_max_y)) {
            reply = "Y is outside the world (" + std::to_string(Config::world_min_y) + ".." +
                    std::to_string(Config::world_max_y) + ")";
            return false;
        }
        game.teleport_player(target);
        reply = "Teleported to " + fmt_coord(target.x) + " " + fmt_coord(target.y) + " " + fmt_coord(target.z);
        return true;
    }

    // --- /tpbiome, /locatebiome ---------------------------------------------
    if (cmd == "tpbiome" || cmd == "locatebiome") {
        if (args.size() < 2) {
            reply = "Usage: /" + cmd + " <biome>  (e.g. mountains, birch_forest; see F3)";
            return false;
        }
        const std::string name = to_lower(join(args, 1));
        glm::vec3 pos;
        std::string found_name;
        if (!game.locate_biome(name, pos, found_name)) {
            reply = "Biome \"" + name + "\" not found within " +
                    std::to_string(Game::k_biome_search_radius) + " blocks";
            return false;
        }
        const std::string where = found_name + " at " + fmt_coord(pos.x) + " " + fmt_coord(pos.z);
        if (cmd == "tpbiome") {
            game.teleport_player(pos);
            reply = "Teleported to " + where;
        } else {
            reply = "Nearest " + where;
        }
        return true;
    }

    // --- /time -------------------------------------------------------------
    if (cmd == "time") {
        const std::string sub = args.size() >= 2 ? to_lower(args[1]) : "";

        if (sub == "query") {
            reply = "Time: " + std::to_string(game.get_day_time_ticks()) + " ticks";
            return true;
        }

        if ((sub == "set" || sub == "add") && args.size() >= 3) {
            const std::string value = to_lower(args[2]);
            // Тики Minecraft: 0 = рассвет, 6000 = полдень, 12000 = закат, 18000 = полночь.
            int ticks = 0;
            bool is_named = true;
            if      (value == "day")      ticks = 1000;
            else if (value == "noon")     ticks = 6000;
            else if (value == "sunset")   ticks = 12000;
            else if (value == "night")    ticks = 13000;
            else if (value == "midnight") ticks = 18000;
            else if (value == "sunrise" || value == "dawn") ticks = 0;
            else is_named = false;

            if (!is_named && !parse_int(value, ticks)) {
                reply = "Invalid time value: " + args[2];
                return false;
            }
            if (sub == "add") {
                if (is_named) { reply = "Usage: /time add <ticks>"; return false; }
                game.add_day_time_ticks(ticks);
            } else {
                if (ticks < 0) { reply = "Time must be >= 0"; return false; }
                game.set_day_time_ticks(ticks);
            }
            reply = "Time is now " + std::to_string(game.get_day_time_ticks()) + " ticks";
            return true;
        }

        reply = "Usage: /time set <day|noon|night|midnight|ticks>  |  /time add <ticks>  |  /time query";
        return false;
    }

    if (cmd=="weather") {
        const auto value=args.size()==2?to_lower(args[1]):"";
        if(value=="query"){reply="Weather: "+std::string(game.weather_name());return true;}
        if(value=="clear")game.set_weather(Weather::Clear);
        else if(value=="cloudy")game.set_weather(Weather::Cloudy);
        else if(value=="rain")game.set_weather(Weather::Rain);
        else if(value=="thunder"){
            if(!game.set_thunderstorm()){
                reply="Thunder is only available in the Overworld.";return false;
            }
        }
        else{reply="Usage: /weather <clear|cloudy|rain|thunder|query>";return false;}
        reply="Weather: "+value;return true;
    }

    // --- /tick -------------------------------------------------------------
    if (cmd == "tick") {
        if (args.size() == 2 && to_lower(args[1]) == "speed") {
            std::ostringstream value;
            value << std::setprecision(4) << game.get_tick_speed();
            reply = "Tick speed: " + value.str() + "x";
            return true;
        }
        if (args.size() != 3 || to_lower(args[1]) != "speed") {
            reply = "Usage: /tick speed <multiplier>";
            return false;
        }
        float speed = 0.0f;
        if (!parse_coord(args[2], 0.0f, speed) || speed <= 0.0f || speed > 100.0f) {
            reply = "Speed must be a number greater than 0 and at most 100";
            return false;
        }
        game.set_tick_speed(speed);
        std::ostringstream value;
        value << std::setprecision(4) << speed;
        reply = "Tick speed set to " + value.str() + "x";
        return true;
    }

    // --- Мобы / игрок ----------------------------------------------------------
    if (cmd == "killall") {
        const int killed = game.kill_all_mobs();
        reply = "Killed " + std::to_string(killed) + (killed == 1 ? " mob" : " mobs");
        return true;
    }

    if (cmd == "kill") {
        if(game.hardcore_dead()){reply="Hardcore: you are already a spectator";return false;}
        game.kill_player();
        reply = "You died";
        return true;
    }

    if (cmd == "spawn") {
        game.goto_spawn();
        reply = "Teleported to spawn";
        return true;
    }

    if(cmd=="gamerule"){
        using namespace World_Game_Rules;
        if(args.size()==1){
            reply.clear();
            for(auto e:entries){if(!reply.empty())reply+=", ";reply+=e.name;reply+=game.game_rule(e.rule)?"=true":"=false";}
            reply+=", randomTickSpeed="+std::to_string(game.random_tick_speed())+", maxEntityCramming="+std::to_string(game.max_entity_cramming());
            return true;
        }
        if(args[1]=="maxEntityCramming"){
            if(args.size()>3){reply="Usage: /gamerule maxEntityCramming [0..4096]";return false;}
            if(args.size()==3){unsigned n=0;const auto& t=args[2];const auto r=std::from_chars(t.data(),t.data()+t.size(),n);
                if(r.ec!=std::errc{}||r.ptr!=t.data()+t.size()||!valid_cramming(n)){reply="Expected an integer from 0 to 4096";return false;}game.set_max_entity_cramming(n);}
            reply="maxEntityCramming = "+std::to_string(game.max_entity_cramming());return true;
        }
        if(args[1]=="randomTickSpeed"){
            if(args.size()>3){reply="Usage: /gamerule randomTickSpeed [0..4096]";return false;}
            if(args.size()==3){
                unsigned speed=0;const auto& token=args[2];
                const auto r=std::from_chars(token.data(),token.data()+token.size(),speed);
                if(r.ec!=std::errc{}||r.ptr!=token.data()+token.size()||!valid_speed(speed)){reply="Expected an integer from 0 to 4096";return false;}
                game.set_random_tick_speed(speed);
            }
            reply="randomTickSpeed = "+std::to_string(game.random_tick_speed());return true;
        }
        const auto rule=parse(args[1]);
        if(!rule){reply="Unknown game rule: "+args[1];return false;}
        if(args.size()>3){reply="Usage: /gamerule <rule> [true|false]";return false;}
        if(args.size()==3){
            const auto value=to_lower(args[2]);
            if(value!="true"&&value!="false"){reply="Expected true or false";return false;}
            game.set_game_rule(*rule,value=="true");
        }
        reply=std::string(name(*rule))+(game.game_rule(*rule)?" = true":" = false");
        return true;
    }

    if(cmd=="difficulty"){
        const auto name=[&]{return game.is_hardcore()&&game.hardcore_tier()!=Hardcore_Rules::Tier::Classic?Hardcore_Rules::tier_name(game.hardcore_tier()):Difficulty_Rules::name(game.get_difficulty());};
        if(args.size()==1){reply="Difficulty: "+std::string(name());return true;}
        if(args.size()!=2){reply="Usage: /difficulty <peaceful|easy|normal|hard>";return false;}
        const auto value=Difficulty_Rules::parse(to_lower(args[1]));
        if(!value){reply="Usage: /difficulty <peaceful|easy|normal|hard>";return false;}
        if(game.is_hardcore()&&*value!=Hardcore_Rules::base_difficulty(game.hardcore_tier())){reply="Hardcore difficulty is locked to hard";return false;}
        game.set_difficulty(*value);
        game.apply_difficulty_policy();
        reply="Difficulty: "+std::string(name());return true;
    }

    if (cmd == "gamemode" || cmd == "gm") {
        if (args.size() != 2) { reply = "Usage: /gamemode <creative|survival|spectator>"; return false; }
        const std::string mode = to_lower(args[1]);
        Game_Mode wanted = Game_Mode::Creative;
        bool spectator = false;
        if (mode == "survival" || mode == "s" || mode == "0")      wanted = Game_Mode::Survival;
        else if (mode == "creative" || mode == "c" || mode == "1") wanted = Game_Mode::Creative;
        else if (mode == "spectator" || mode == "sp" || mode == "2") spectator = true;
        else { reply = "Unknown game mode: " + args[1]; return false; }

        if(!Hardcore_Rules::permits_mode(game.hardcore_state(),wanted==Game_Mode::Survival,spectator)){reply="Hardcore game mode is locked";return false;}
        game.apply_game_mode(wanted, spectator);
        reply = "Game mode: " + game.get_game_mode_name();
        return true;
    }

    if (cmd == "fly") {
        if (game.get_game_mode() == Game_Mode::Survival) { reply = "Flight is only available in Creative"; return false; }
        game.toggle_fly();
        reply = "Flying toggled";
        return true;
    }

    // --- /give <block> [count] -----------------------------------------------
    if (cmd == "give") {
        if (args.size() < 2 || args.size() > 3) { reply = "Usage: /give <block> [count]"; return false; }
        Block_Types type;
        if (!find_block(args[1], false, type)) { reply = "Unknown block: " + args[1]; return false; }
        if(type==Block_Types::Knight_Challenge_Seal){reply="The Challenge Seal is retired.";return false;}

        int count = 1;
        if (args.size() == 3 && !parse_int(args[2], count)) { reply = "Invalid count: " + args[2]; return false; }
        count = std::clamp(count, 1, 2304); // 36 слотов * 64

        const int added = game.give_item(type, count);
        if (added <= 0) { reply = "Inventory is full"; return false; }
        reply = "Gave " + std::to_string(added) + " x " + get_block_props(type).name;
        if (added < count) reply += " (inventory full)";
        return true;
    }

    // --- /boss <вид> --------------------------------------------------------------
    if (cmd == "boss") {
        if (args.size() != 2) { reply = "Usage: /boss <knight|colossus|stalker|moon_princess|sun_princess>"; return false; }
        const std::string kind = to_lower(args[1]);
        Boss_Kind boss_kind;
        if (kind == "knight" || kind == "knight_ai") boss_kind = Boss_Kind::Knight;
        else if (kind == "stone_colossus" || kind == "colossus") boss_kind = Boss_Kind::Stone_Colossus;
        else if (kind == "shadow_stalker" || kind == "stalker") boss_kind = Boss_Kind::Shadow_Stalker;
        else if (kind == "moon_princess" || kind == "moon") boss_kind = Boss_Kind::Moon_Princess;
        else if (kind == "sun_princess" || kind == "sun") boss_kind = Boss_Kind::Sun_Princess;
        else { reply = "Unknown boss: " + args[1]; return false; }
        if (!game.summon_boss(boss_kind)) { reply = "Boss model failed to load or is missing required resources (see log)"; return false; }
        reply = "Boss summoned: " + std::string(boss_stats(boss_kind).label);
        return true;
    }

    // --- /dungeon [seed] ---------------------------------------------------------
    if (cmd == "dungeon") {
        if (args.size() > 2) { reply = "Usage: /dungeon [seed]"; return false; }
        std::uint32_t seed = std::random_device{}();
        if (args.size() == 2) {
            char* end = nullptr;
            const unsigned long parsed = std::strtoul(args[1].c_str(), &end, 10);
            if (end == args[1].c_str() || *end != '\0') { reply = "Seed must be a number"; return false; }
            seed = static_cast<std::uint32_t>(parsed);
        }
        const glm::vec3 p = game.get_player_position();
        const glm::ivec3 origin(static_cast<int>(std::floor(p.x)), static_cast<int>(std::floor(p.y)),
                                static_cast<int>(std::floor(p.z)));
        if (!game.build_dungeon(origin, seed)) { reply = "Dungeon build rejected (bounds, unloaded chunks, existing containers or resources)"; return false; }
        reply = "Dungeon built, seed " + std::to_string(seed);
        return true;
    }

    // --- /mine [seed] ------------------------------------------------------------
    if (cmd == "mine") {
        if (args.size() > 2) { reply = "Usage: /mine [seed]"; return false; }
        std::uint32_t seed = std::random_device{}();
        if (args.size() == 2) {
            char* end = nullptr;
            const unsigned long parsed = std::strtoul(args[1].c_str(), &end, 10);
            if (end == args[1].c_str() || *end != '\0') { reply = "Seed must be a number"; return false; }
            seed = static_cast<std::uint32_t>(parsed);
        }
        const glm::vec3 p = game.get_player_position();
        const glm::ivec3 origin(static_cast<int>(std::floor(p.x)), static_cast<int>(std::floor(p.y)),
                                static_cast<int>(std::floor(p.z)));
        if (!game.build_mine(origin, seed)) { reply = "Mine build failed (world bounds / unloaded chunks?)"; return false; }
        reply = "Mine built, seed " + std::to_string(seed);
        return true;
    }

    // --- /temple [seed] or /ruin [seed] ------------------------------------------
    if(cmd=="temple" || cmd=="ruin"){
        if(args.size()>2){reply="Usage: /"+cmd+" [seed]";return false;}
        std::uint32_t seed=std::random_device{}();
        if(args.size()==2){
            char* end=nullptr;
            const unsigned long parsed=std::strtoul(args[1].c_str(),&end,10);
            if(end==args[1].c_str() || *end!='\0' || parsed>UINT32_MAX){reply="Seed must be a uint32";return false;}
            seed=static_cast<std::uint32_t>(parsed);
        }
        const glm::vec3 p=game.get_player_position();
        const glm::ivec3 origin(int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z)));
        if(!game.build_temple(origin,seed,cmd=="ruin")){
            reply="Structure build failed (world bounds / unloaded chunks?)";return false;
        }
        reply=(cmd=="ruin"?"Ruins":"Sanctuary")+std::string(" built, seed ")+std::to_string(seed);
        return true;
    }

    // --- /ocean [seed] and /oceanruin [seed] -----------------------------
    if(cmd=="ocean" || cmd=="oceanruin"){
        if(args.size()>2){reply="Usage: /"+cmd+" [seed]";return false;}
        std::uint32_t seed=std::random_device{}();
        if(args.size()==2){
            char* end=nullptr;
            const unsigned long parsed=std::strtoul(args[1].c_str(),&end,10);
            if(end==args[1].c_str() || *end!='\0' || parsed>UINT32_MAX){reply="Seed must be a uint32";return false;}
            seed=static_cast<std::uint32_t>(parsed);
        }
        const glm::vec3 p=game.get_player_position();
        const glm::ivec3 origin(int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z)));
        if(!game.build_ocean(origin,seed,cmd=="oceanruin")){
            reply="Underwater build failed (world bounds / unloaded chunks?)";return false;
        }
        reply=(cmd=="oceanruin"?"Ocean ruins":"Sunken observatory")+std::string(" built, seed ")+std::to_string(seed);
        return true;
    }

    // --- /fortress [seed] and /fallenfortress [seed] -----------------------------
    if(cmd=="fortress" || cmd=="fallenfortress"){
        if(args.size()>2){reply="Usage: /"+cmd+" [seed]";return false;}
        std::uint32_t seed=std::random_device{}();
        if(args.size()==2){
            char* end=nullptr;
            const unsigned long parsed=std::strtoul(args[1].c_str(),&end,10);
            if(end==args[1].c_str() || *end!='\0' || parsed>UINT32_MAX){reply="Seed must be a uint32";return false;}
            seed=static_cast<std::uint32_t>(parsed);
        }
        const glm::vec3 p=game.get_player_position();
        const glm::ivec3 origin(int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z)));
        if(!game.build_fortress(origin,seed,cmd=="fallenfortress")){
            reply="Fortress build failed (world bounds / unloaded chunks?)";return false;
        }
        reply=(cmd=="fallenfortress"?"Ruined fortress":"Fortress")+std::string(" built, seed ")+std::to_string(seed);
        return true;
    }

    // --- /portal <dimension> -------------------------------------------------------
    if (cmd == "portal") {
        std::string names;
        for (const std::string& dimension : dimension_names()) {
            if (!names.empty()) names += ", ";
            names += dimension;
        }
        if (args.size() == 3 && to_lower(args[1]) == "build") {
            const std::string type = to_lower(args[2]);
            if (!game.build_portal(type)) { reply = "Cannot build portal here (invalid type, world height or unavailable player)"; return false; }
            reply = game.is_portal_build_pending()
                ? "Portal queued (waiting for nearby chunks): " + type
                : "Built active " + type + " portal in front of player";
            return true;
        }
        if (args.size() == 2 && to_lower(args[1]) == "status") {
            reply = "Dimension: " + std::string(get_dimension_info(dimension_from_name(game.get_dimension_name())).display_name);
            if (game.is_portal_build_pending())
                reply += "\nPending portal build: " + game.pending_portal_build_type();
            else
                reply += "\nPending portal build: none";
            return true;
        }
        if (args.size() == 2 && to_lower(args[1]) == "ignite") {
            if (!game.ignite_nether_portal()) { reply = "No valid 4x5 obsidian frame nearby"; return false; }
            reply = "Nether portal activated";
            return true;
        }
        if (args.size() != 2) { reply = "Usage: /portal <dimension|build nether|build rift|ignite|status>  (" + names + ")"; return false; }
        const std::string target = to_lower(args[1]);
        if (!find_dimension_info(target)) { reply = "Unknown dimension: " + args[1] + "  (" + names + ")"; return false; }
        if (!game.switch_dimension(target)) { reply = "Dimension transition request rejected; see game log"; return false; }
        reply = "Portal: requested " + std::string(get_dimension_info(dimension_from_name(target)).display_name);
        return true;
    }

    // --- /enchant durability <1-3> -------------------------------------------------
    if (cmd == "enchant") {
        int level = 0;
        if (args.size() != 3 || to_lower(args[1]) != "durability" || !parse_int(args[2], level)) {
            reply = "Usage: /enchant durability <1-3>";
            return false;
        }
        if (level < 1 || level > 3) { reply = "Level must be 1..3"; return false; }
        if (!game.enchant_held_item(level)) { reply = "Hold a tool or armor piece with durability"; return false; }
        reply = "Durability enchanted to level " + std::to_string(level);
        return true;
    }

    // --- /setblock x y z <block> ------------------------------------------------
    if (cmd == "setblock" || cmd == "testforblock") {
        if (args.size() != 5) { reply = "Usage: /"+cmd+" <x> <y> <z> <block>"; return false; }
        const glm::vec3 base = game.get_player_position();
        glm::vec3 pos;
        if (!parse_coord(args[1], base.x, pos.x) ||
            !parse_coord(args[2], base.y, pos.y) ||
            !parse_coord(args[3], base.z, pos.z)) {
            reply = "Invalid coordinates";
            return false;
        }
        const auto state=Copper_Block_State::parse(to_lower(args[4]),[](std::string_view name)->std::optional<Block_Types>{
            Block_Types t;
            if(find_block(std::string(name),true,t))return t;
            return {};
        });
        if(!state){reply="Unknown block or unsupported state: "+args[4];return false;}
        const auto type=state->type;

        if(!std::isfinite(pos.x)||!std::isfinite(pos.y)||!std::isfinite(pos.z)||
           glm::any(glm::greaterThan(glm::abs(pos),glm::vec3(16000000.f)))){
            reply="Coordinates out of range.";return false;
        }
        const int x = static_cast<int>(std::floor(pos.x));
        const int y = static_cast<int>(std::floor(pos.y));
        const int z = static_cast<int>(std::floor(pos.z));
        if(cmd=="testforblock") {
            const auto actual=game.inspect_block_at(x,y,z);
            if(!actual){reply="Block is outside the loaded world.";return false;}
            const auto name=*actual==Block_Types::Air?"Air":get_block_props(*actual).name;
            const bool same=*actual==type||(*actual==Block_Types::Repeater_On&&type==Block_Types::Repeater)||
                (*actual==Block_Types::Copper_Lamp_On&&type==Block_Types::Copper_Lamp)||
                (*actual==Block_Types::Memory_Lantern_On&&type==Block_Types::Memory_Lantern)||
                (*actual==Block_Types::Signal_Clamp_Off&&type==Block_Types::Signal_Clamp);
            const bool matched=same&&(!state->mask||!((game.inspect_block_meta_at(x,y,z)^state->meta)&state->mask))&&
                (!state->wire_arms||game.inspect_wire_flat_arms_at(x,y,z)==state->wire_arms)&&
                (!state->repeater_powered||((*actual==Block_Types::Repeater_On)==*state->repeater_powered));
            reply=(matched?"Matched ":"Found ")+name;
            return matched;
        }
        if(type==Block_Types::Knight_Challenge_Seal){reply="The Challenge Seal is retired.";return false;}
        if (!game.set_block_at(x, y, z, type,state->meta)) {
            reply = "Can't place there (chunk not loaded or Y outside the world)";
            return false;
        }
        reply = "Placed " + std::string(type == Block_Types::Air ? "Air" : get_block_props(type).name) +
                " at " + std::to_string(x) + " " + std::to_string(y) + " " + std::to_string(z);
        return true;
    }

    // --- /summon <вид> [count] --------------------------------------------------------
    if (cmd == "summon") {
        std::string what = args.size() >= 2 ? to_lower(args[1]) : "pig";
        if (what.size() > 1 && what.back() == 's') what.pop_back(); // pigs -> pig, skeletons -> skeleton
        const char* usage = "Usage: /summon <pig|horse|storm_horse|cow|sheep|chicken|zombie|young_zombie|dune_worn|skeleton|rime_archer|spider|spore_crawler|rift_scarab|witch|slime|fish|jellyfish|dolphin|squid|turtle|axolotl|cat|dog|rabbit|giant_jellyfish|slime_jellyfish|emberback|bloodroot_fang|azure_phantom|echo_wailer|basalt_hopper|ashen_wolf|dappled_ocelot|crested_whistler|sporeback|bat|llama> [count]";
        if (what != "pig" && what != "horse" && what != "storm_horse" && what != "cow" && what != "sheep" && what != "chicken" && what != "zombie" && what != "young_zombie" && what != "dune_worn" && what != "skeleton" && what != "rime_archer" && what != "spider" && what != "spore_crawler" && what != "rift_scarab" && what != "witch" && what != "slime" && what != "fish" && what != "jellyfish" && what != "dolphin" && what != "squid" && what != "turtle" && what != "axolotl" && what != "cat" && what != "dog" && what != "rabbit" && what != "giant_jellyfish" && what != "slime_jellyfish" && what != "emberback" && what != "bloodroot_fang" && what != "azure_phantom" && what != "echo_wailer" && what != "basalt_hopper" && what != "ashen_wolf" && what != "dappled_ocelot" && what != "crested_whistler" && what != "sporeback" && what != "bat" && what != "llama") {
            reply = usage;
            return false;
        }
        if(Difficulty_Rules::is_peaceful(game.get_difficulty())&&
           (what=="zombie"||what=="young_zombie"||what=="dune_worn"||what=="skeleton"||what=="rime_archer"||
            what=="spider"||what=="spore_crawler"||what=="rift_scarab"||what=="witch"||what=="slime"||
            what=="dusk_harrow"||what=="emberback"||what=="bloodroot_fang"||what=="azure_phantom"||
            what=="echo_wailer"||what=="basalt_hopper")){
            reply="Hostile mobs do not spawn in Peaceful";return false;
        }
        int count = 1;
        if (args.size() >= 3 && !parse_int(args[2], count)) { reply = "Invalid count: " + args[2]; return false; }
        count = std::clamp(count, 1, 50);
        int spawned = 0;
        if (what == "pig") spawned = game.summon_pigs(count);
        else if (what == "horse") spawned = game.summon_horses(count);
        else if (what == "storm_horse") spawned = game.summon_storm_horses(count);
        else if (what == "cow") spawned = game.summon_cows(count);
        else if (what == "sheep") spawned = game.summon_sheep(count);
        else if (what == "chicken") spawned = game.summon_chickens(count);
        else if (what == "zombie") spawned = game.summon_zombies(count);
        else if (what == "young_zombie") spawned = game.summon_zombies(count,true);
        else if (what == "dune_worn") spawned = game.summon_enemy(Hostile_Kind::DuneWorn,count);
        else if (what == "rime_archer") spawned = game.summon_enemy(Hostile_Kind::RimeArcher,count);
        else if (what == "spider") spawned = game.summon_spiders(count);
        else if (what == "spore_crawler") spawned = game.summon_enemy(Hostile_Kind::SporeCrawler,count);
        else if (what == "rift_scarab") spawned = game.summon_enemy(Hostile_Kind::RiftScarab,count);
        else if (what == "witch") spawned = game.summon_enemy(Hostile_Kind::Witch,count);
        else if (what == "slime") spawned = game.summon_enemy(Hostile_Kind::Slime,count);
        else if (what == "dusk_harrow") spawned = game.summon_enemy(Hostile_Kind::DuskHarrow,count);
        else if (what == "emberback") spawned = game.summon_enemy(Hostile_Kind::Emberback,count);
        else if (what == "bloodroot_fang") spawned = game.summon_enemy(Hostile_Kind::BloodrootFang,count);
        else if (what == "azure_phantom") spawned = game.summon_enemy(Hostile_Kind::AzurePhantom,count);
        else if (what == "echo_wailer") spawned = game.summon_enemy(Hostile_Kind::EchoWailer,count);
        else if (what == "basalt_hopper") spawned = game.summon_enemy(Hostile_Kind::BasaltHopper,count);
        else if (what == "ashen_wolf") spawned = game.summon_aquatic(Aquatic::Kind::Wolf,count);
        else if (what == "dappled_ocelot") spawned = game.summon_aquatic(Aquatic::Kind::Ocelot,count);
        else if (what == "crested_whistler") spawned = game.summon_aquatic(Aquatic::Kind::CrestedWhistler,count);
        else if (what == "sporeback") spawned = game.summon_aquatic(Aquatic::Kind::Sporeback,count);
        else if (what == "bat") spawned = game.summon_aquatic(Aquatic::Kind::Bat,count);
        else if (what == "fish") spawned = game.summon_aquatic(Aquatic::Kind::Fish,count);
        else if (what == "jellyfish") spawned = game.summon_aquatic(Aquatic::Kind::Jellyfish,count);
        else if (what == "dolphin") spawned = game.summon_aquatic(Aquatic::Kind::Dolphin,count);
        else if (what == "squid") spawned = game.summon_aquatic(Aquatic::Kind::Squid,count);
        else if (what == "turtle") spawned = game.summon_aquatic(Aquatic::Kind::Turtle,count);
        else if (what == "axolotl") spawned = game.summon_aquatic(Aquatic::Kind::Axolotl,count);
        else if (what == "cat") spawned = game.summon_aquatic(Aquatic::Kind::Cat,count);
        else if (what == "dog") spawned = game.summon_aquatic(Aquatic::Kind::Dog,count);
        else if (what == "rabbit") spawned = game.summon_aquatic(Aquatic::Kind::Rabbit,count);
        else if (what == "llama") spawned = game.summon_aquatic(Aquatic::Kind::Llama,count);
        else if (what == "giant_jellyfish") spawned = game.summon_aquatic(Aquatic::Kind::GiantJellyfish,count);
        else if (what == "slime_jellyfish") spawned = game.summon_aquatic(Aquatic::Kind::SlimeJellyfish,count);
        else spawned = game.summon_skeletons(count);
        if (spawned <= 0) { reply = "Failed to summon " + what + " (no suitable habitat or model unavailable?)"; return false; }
        reply = "Summoned " + std::to_string(spawned) + " " + what + (spawned == 1 ? "" : "s");
        return true;
    }

    if (cmd == "breed") {
        const std::string what = args.size() >= 2 ? to_lower(args[1]) : "";
        if (what != "pig" && what != "cow" && what != "horse" && what != "sheep" && what != "chicken") { reply = "Usage: /breed <pig|cow|sheep|horse|chicken>"; return false; }
        reply = "Ready to breed: " + std::to_string(game.breed_all(what)) + " " + what + "(s)";
        return true;
    }

    if (cmd == "clear") {
        reply = "Removed " + std::to_string(game.clear_dropped_items()) + " dropped items";
        return true;
    }

    reply = "Unknown command: /" + args[0] + "  (try /help)";
    return false;
}

// ---------------------------------------------------------------------------
//  Tab-дополнение
// ---------------------------------------------------------------------------
std::vector<std::string> get_command_completions(const std::string& raw_input) {
    std::vector<std::string> result;

    const bool has_slash = !raw_input.empty() && raw_input[0] == '/';
    if (!has_slash) return result; // обычные сообщения не дополняем

    const std::string input = raw_input.substr(1);
    const bool ends_with_space = !input.empty() && input.back() == ' ';
    const std::vector<std::string> tokens = tokenize(input);

    // Список кандидатов на текущий (последний) токен + префикс перед ним.
    std::vector<std::string> candidates;
    std::string prefix_text = "/";       // всё, что уже введено до дополняемого слова
    std::string partial;                 // недописанное слово

    if (tokens.empty() || (tokens.size() == 1 && !ends_with_space)) {
        partial = tokens.empty() ? "" : tokens[0];
        for (const Command_Info& info : k_commands) candidates.push_back(info.name);
    } else {
        const std::string cmd = to_lower(tokens[0]);
        const size_t word_index = ends_with_space ? tokens.size() : tokens.size() - 1;
        partial = ends_with_space ? "" : tokens.back();
        for (size_t i = 0; i < word_index; ++i) prefix_text += tokens[i] + " ";

        if (cmd == "expedition" && word_index == 1) {
            candidates = {"start","status","mark","report","abandon"};
        } else if (cmd == "give" && word_index == 1) {
            const Block_Registry& registry = Block_Registry::get_instance();
            for (size_t raw_id = 1; raw_id < Block_Registry::get_instance().id_capacity(); ++raw_id) {
                const Block_ID id = static_cast<Block_ID>(raw_id);
                const std::string& name = registry.get_properties(id).name;
                if (!name.empty()&&id!=Block_ID(Block_Types::Knight_Challenge_Seal)) candidates.push_back(block_key(name));
            }
        } else if ((cmd == "setblock" || cmd == "testforblock") && word_index == 4) {
            const Block_Registry& registry = Block_Registry::get_instance();
            for (size_t raw_id = 0; raw_id < Block_Registry::get_instance().id_capacity(); ++raw_id) {
                const Block_ID id = static_cast<Block_ID>(raw_id);
                const std::string& name = registry.get_properties(id).name;
                if (!name.empty()&&(cmd=="testforblock"||id!=Block_ID(Block_Types::Knight_Challenge_Seal)))
                    candidates.push_back(block_key(name));
            }
        } else if ((cmd == "tpbiome" || cmd == "locatebiome") && word_index == 1) {
            for (const char* biome : k_biome_hints) candidates.push_back(biome);
        } else if (cmd=="gamerule"&&word_index==1){
            for(auto e:World_Game_Rules::entries)candidates.emplace_back(e.name);
            candidates.emplace_back("randomTickSpeed");candidates.emplace_back("maxEntityCramming");
        } else if (cmd=="gamerule"&&word_index==2){
            if(tokens.size()>1&&tokens[1]=="randomTickSpeed")candidates={"0","3","20","100"};
            else if(tokens.size()>1&&tokens[1]=="maxEntityCramming")candidates={"0","24","48","100"};
            else candidates={"true","false"};
        } else if (cmd=="difficulty"&&word_index==1){
            candidates={"peaceful","easy","normal","hard"};
        } else if ((cmd == "gamemode" || cmd == "gm") && word_index == 1) {
            candidates = {"creative", "survival"};
        } else if (cmd == "time" && word_index == 1) {
            candidates = {"set", "add", "query"};
        } else if (cmd == "tick" && word_index == 1) {
            candidates = {"speed"};
        } else if (cmd == "time" && word_index == 2 && to_lower(tokens[1]) == "set") {
            candidates = {"day", "noon", "sunset", "night", "midnight", "sunrise"};
        } else if (cmd == "summon" && word_index == 1) {
            candidates = {"pig", "horse", "storm_horse", "cow", "sheep", "chicken", "zombie", "young_zombie", "dune_worn", "skeleton", "rime_archer", "spider", "fish", "jellyfish", "dolphin", "squid", "turtle", "axolotl", "cat", "dog", "rabbit", "giant_jellyfish", "slime_jellyfish", "ashen_wolf", "dappled_ocelot", "crested_whistler", "sporeback", "bat", "llama"};
        } else if (cmd == "breed" && word_index == 1) {
            candidates = {"pig", "horse", "cow", "sheep", "chicken"};
        } else if (cmd == "portal" && word_index == 1) {
            candidates = dimension_names();
            candidates.push_back("build");
            candidates.push_back("ignite");
            candidates.push_back("status");
        } else if (cmd == "portal" && word_index == 2 && to_lower(tokens[1]) == "build") {
            candidates = {"nether", "rift"};
        } else if (cmd == "help" && word_index == 1) {
            for (const Command_Info& info : k_commands) candidates.push_back(info.name);
        }
    }

    const std::string lowered = to_lower(partial);
    std::sort(candidates.begin(), candidates.end());
    candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
    for (const std::string& candidate : candidates) {
        if (candidate.compare(0, lowered.size(), lowered) == 0) {
            result.push_back(prefix_text + candidate);
        }
    }
    return result;
}
