#include "utils/profiling/Save_Phase_Trace.h"
#include "utils/configs/Config_World.h"
#include "world/storage/World_File.h"
#include "world/storage/World_Chunk_Read.h"
#include "world/storage/Atomic_File.h"
#include "entities/effects/Player_Burn.h"

#include "utils/logging/Logger.h"

#include <charconv>
#include <cstdlib>
#include <cctype>
#include <fstream>
#include <array>
#include <cstring>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>
#include <shared_mutex>
#include <string_view>

namespace {
    std::shared_mutex legacy_migration_gate;
    void skip_whitespace(const std::string& input, size_t& position) {
        while (position < input.size() && std::isspace(static_cast<unsigned char>(input[position]))) {
            ++position;
        }
    }

    std::optional<std::string> read_string_field(const std::string& input, const std::string& key) {
        const std::string marker = "\"" + key + "\"";
        size_t position = input.find(marker);
        if (position == std::string::npos) {
            return std::nullopt;
        }

        position = input.find(':', position + marker.size());
        if (position == std::string::npos) {
            return std::nullopt;
        }
        ++position;
        skip_whitespace(input, position);
        if (position >= input.size() || input[position] != '\"') {
            return std::nullopt;
        }
        ++position;

        std::string value;
        while (position < input.size()) {
            const char character = input[position++];
            if (character == '\"') {
                return value;
            }
            if (character != '\\' || position >= input.size()) {
                value += character;
                continue;
            }

            const char escaped = input[position++];
            switch (escaped) {
                case '\"': value += '\"'; break;
                case '\\': value += '\\'; break;
                case 'n': value += '\n'; break;
                default: return std::nullopt;
            }
        }

        return std::nullopt;
    }

    std::optional<std::uint32_t> read_uint32_field(const std::string& input, const std::string& key) {
        const std::string marker = "\"" + key + "\"";
        size_t position = input.find(marker);
        if (position == std::string::npos) {
            return std::nullopt;
        }

        position = input.find(':', position + marker.size());
        if (position == std::string::npos) {
            return std::nullopt;
        }
        ++position;
        skip_whitespace(input, position);

        std::uint32_t value = 0;
        const char* first = input.data() + position;
        const char* last = input.data() + input.size();
        const auto [end, error] = std::from_chars(first, last, value);
        if (error != std::errc{} || end == first) {
            return std::nullopt;
        }
        size_t end_position = static_cast<size_t>(end - input.data());
        skip_whitespace(input, end_position);
        if (end_position < input.size() && input[end_position] != ',' && input[end_position] != '}') {
            return std::nullopt;
        }
        return value;
    }

    // New generation gates must never become enabled by an old name, a
    // nested extension, duplicate fields, or a noncanonical numeric value.
    // Scan top-level quoted fields only; leave legacy field behavior unchanged.
    std::optional<uint32_t> read_exact_top_unsigned(const std::string& input,std::string_view key,bool* present=nullptr){
        if(present)*present=false;
        size_t at=0;
        skip_whitespace(input,at);
        if(at==input.size()||input[at]!='{')return std::nullopt;
        size_t depth=0;
        char previous=0;
        bool found=false;
        std::optional<uint32_t> parsed;
        while(at<input.size()){
            const char ch=input[at++];
            if(std::isspace(static_cast<unsigned char>(ch)))continue;
            if(ch=='"'){
                const size_t start=at;
                while(at<input.size()&&input[at]!='"'){
                    if(input[at++]=='\\'&&at<input.size())++at;
                }
                if(at==input.size())return std::nullopt;
                const std::string_view token(input.data()+start,at-start);
                ++at;
                if(depth==1&&(previous=='{'||previous==',')&&token==key){
                    if(present)*present=true;
                    if(found)return std::nullopt;
                    found=true;
                    size_t value=at;
                    skip_whitespace(input,value);
                    if(value==input.size()||input[value++]!=':')return std::nullopt;
                    skip_whitespace(input,value);
                    uint32_t number=0;
                    const char* first=input.data()+value;
                    const auto [end,ec]=std::from_chars(first,input.data()+input.size(),number);
                    if(ec!=std::errc{}||end==first||(*first=='0'&&end-first!=1))return std::nullopt;
                    value=static_cast<size_t>(end-input.data());
                    skip_whitespace(input,value);
                    if(value==input.size()||(input[value]!=','&&input[value]!='}'))return std::nullopt;
                    parsed=number;
                }
            }else if(ch=='{'||ch=='['){
                ++depth;
            }else if(ch=='}'||ch==']'){
                if(depth==0)return std::nullopt;
                if(--depth==0){
                    skip_whitespace(input,at);
                    return ch=='}'&&at==input.size()&&found?parsed:std::nullopt;
                }
            }
            previous=ch;
        }
        return std::nullopt;
    }

    bool read_exact_opt_in(const std::string& input,std::string_view key){
        return read_exact_top_unsigned(input,key)==1u;
    }

    // None means there is no such top-level field. An empty engaged value
    // means it exists but is malformed; each field decoder fails closed.
    std::optional<std::string_view> read_exact_top_bounded_string(std::string_view input,std::string_view key,size_t max_bytes=72){
        size_t i=0,depth=0;char previous=0;bool seen=false;
        std::optional<std::string_view> value;
        while(i<input.size()){
            const char c=input[i++];
            if(std::isspace(static_cast<unsigned char>(c)))continue;
            if(c=='"'){
                const size_t start=i;
                while(i<input.size()&&input[i]!='"'){
                    if(input[i++]=='\\'&&i<input.size())++i;
                }
                if(i==input.size())return seen?std::optional<std::string_view>{std::string_view{}}:std::nullopt;
                const auto name=input.substr(start,i-start);++i;
                if(depth==1&&(previous=='{'||previous==',')&&name==key){
                    if(seen)return std::string_view{};
                    seen=true;
                    size_t j=i;
                    auto ws=[&]{while(j<input.size()&&std::isspace(static_cast<unsigned char>(input[j])))++j;};
                    ws();
                    if(j==input.size()||input[j++]!=':')return std::string_view{};
                    ws();
                    if(j==input.size()||input[j++]!='"')return std::string_view{};
                    const size_t begin=j;
                    while(j<input.size()&&input[j]!='"'){
                        if(input[j]=='\\'||static_cast<unsigned char>(input[j])<32||j-begin>=max_bytes)return std::string_view{};
                        ++j;
                    }
                    if(j==input.size())return std::string_view{};
                    value=input.substr(begin,j-begin);++j;ws();
                    if(j==input.size()||(input[j]!='}'&&input[j]!=','))return std::string_view{};
                }
            }else if(c=='{'||c=='['){
                ++depth;
            }else if(c=='}'||c==']'){
                if(!depth)return seen?std::optional<std::string_view>{std::string_view{}}:std::nullopt;
                if(--depth==0){
                    while(i<input.size()&&std::isspace(static_cast<unsigned char>(input[i])))++i;
                    return i==input.size()&&c=='}'?value:
                        seen?std::optional<std::string_view>{std::string_view{}}:std::nullopt;
                }
            }
            previous=c;
        }
        return seen?std::optional<std::string_view>{std::string_view{}}:std::nullopt;
    }

    std::optional<float> read_float_field(const std::string& input, const std::string& key) {
        const std::string marker = "\"" + key + "\"";
        size_t position = input.find(marker);
        if (position == std::string::npos) return std::nullopt;
        position = input.find(':', position + marker.size());
        if (position == std::string::npos) return std::nullopt;
        ++position;
        skip_whitespace(input, position);
        char* end = nullptr;
        const float value = std::strtof(input.c_str() + position, &end);
        if (end == input.c_str() + position) return std::nullopt;
        return value;
    }

    std::string escape_json(const std::string& value) {
        std::string escaped;
        escaped.reserve(value.size());
        for (const char character : value) {
            switch (character) {
                case '\"': escaped += "\\\""; break;
                case '\\': escaped += "\\\\"; break;
                case '\n': escaped += "\\n"; break;
                default: escaped += character; break;
            }
        }
        return escaped;
    }
}

World_File::World_File(std::filesystem::path path)
    : m_path(std::move(path))
{}

bool World_File::load(World_Settings& settings) const {
    std::ifstream file(m_path);
    if (!file) {
        return false;
    }

    const std::string contents{
        std::istreambuf_iterator<char>(file),
        std::istreambuf_iterator<char>()
    };

    settings.classic_landmarks = read_uint32_field(contents,"classic_landmarks").value_or(0)==1;
    settings.stone_borer_nests = read_uint32_field(contents,"stone_borer_nests").value_or(0)==1;
    settings.heathwatch_landmarks = read_uint32_field(contents,"heathwatch_landmarks").value_or(0)==1;
    settings.rift_equipment_rewards = read_uint32_field(contents,"rift_equipment_rewards").value_or(0)==1;
    settings.rift_shrines = read_uint32_field(contents,"rift_shrines").value_or(0)==1;
    settings.rift_well_rooms = read_exact_opt_in(contents,"rift_well_rooms");
    settings.cold_families_v1 = read_exact_opt_in(contents,"cold_families_v1");
    settings.storm_raid_v1=read_exact_opt_in(contents,"storm_raid_v1");
    settings.storm_raid=settings.storm_raid_v1?Storm_Raid_State::decode(read_exact_top_bounded_string(contents,"storm_raid_state")):
                                              Storm_Raid_State::State{};
    settings.bird_raids_v1=read_exact_opt_in(contents,"bird_raids_v1");
    settings.bird_raid_last_day=-1;
    if(settings.bird_raids_v1){
        if(auto day=read_exact_top_unsigned(contents,"bird_raid_last_day");day&&*day<=2147483647u)
            settings.bird_raid_last_day=static_cast<int>(*day);
    }
    settings.web_riders_v1 = read_exact_opt_in(contents,"web_riders_v1");
    settings.web_rider_last_day=-1;
    if (settings.web_riders_v1) {
        if (auto day=read_exact_top_unsigned(contents,"web_rider_last_day");day&&*day<=2147483647u)
            settings.web_rider_last_day=static_cast<int>(*day);
    }
    settings.ocean_salvage_halls = read_exact_opt_in(contents,"ocean_salvage_halls");
    settings.bastion_foundry = read_exact_opt_in(contents,"bastion_foundry");
    settings.village_night_watch = read_exact_opt_in(contents,"village_night_watch");
    settings.marsh_hut_residents = read_exact_opt_in(contents,"marsh_hut_residents");
    settings.rift_pass_routes = read_exact_opt_in(contents,"rift_pass_routes");
    settings.jungle_shrine_puzzles = read_exact_opt_in(contents,"jungle_shrine_puzzles");
    settings.snow_refuges = read_uint32_field(contents,"snow_refuges").value_or(0)==1;
    settings.desert_cisterns = read_exact_opt_in(contents,"desert_cisterns");
    settings.mine_broods = read_exact_opt_in(contents,"mine_broods");
    settings.generation_algorithm = 1; // absent in existing saves
    bool parsed_any_field = false;
    if (const auto name = read_string_field(contents, "name")) {
        settings.name = *name;
        parsed_any_field = true;
    }
    if (const auto folder = read_string_field(contents, "generation_folder")) {
        settings.generation_folder = *folder;
        parsed_any_field = true;
    }
    if (const auto seed = read_uint32_field(contents, "seed")) {
        settings.seed = *seed;
        parsed_any_field = true;
    }

    if (const auto algorithm = read_uint32_field(contents,"generation_algorithm")) {
        if (*algorithm != 1u && *algorithm != 2u && *algorithm != 3u && *algorithm != 4u && *algorithm != 5u && *algorithm != 6u && *algorithm != 7u && *algorithm != 8u && *algorithm != 9u) return false;
        settings.generation_algorithm = *algorithm;
    }
    bool hydrologyPresent=false;
    const auto hydro=read_exact_top_unsigned(contents,"hydrology_revision",&hydrologyPresent);
    if(hydrologyPresent&&!hydro)return false;
    settings.hydrology_revision=hydro.value_or(1);
    if(settings.hydrology_revision!=1&&(settings.hydrology_revision!=2||settings.generation_algorithm!=9))return false;
    if (const auto dim = read_string_field(contents, "dimension")) settings.dimension = *dim;
    if (const auto biome = read_string_field(contents, "biome")) settings.biome = *biome;
    if (const auto mode = read_string_field(contents, "game_mode")) settings.game_mode = *mode;
    if (const auto played = read_string_field(contents, "last_played")) settings.last_played = *played;
    const auto px = read_float_field(contents, "player_x");
    const auto py = read_float_field(contents, "player_y");
    const auto pz = read_float_field(contents, "player_z");
    settings.has_player_position = px && py && pz;
    if (settings.has_player_position) { settings.player_x = *px; settings.player_y = *py; settings.player_z = *pz; }
    settings.enchant_seed=read_uint32_field(contents,"enchant_seed").value_or(0x5A19F37Bu);
    settings.player_absorption=read_uint32_field(contents,"player_absorption").value_or(0);
    settings.player_effects=read_string_field(contents,"player_effects").value_or("");
    const auto vitals=read_exact_top_bounded_string(contents,"player_vitals_v1",128);
    settings.player_vitals=vitals?Player_Vitals::decode(*vitals):std::nullopt;
    const auto stored_bed=read_exact_top_bounded_string(contents,"bed_respawn_v1");
    settings.bed_respawn=stored_bed?Bed_Respawn::decode(*stored_bed):std::nullopt;
    bool difficultyPresent=false;
    const auto difficultyId=read_exact_top_unsigned(contents,"difficulty_v1",&difficultyPresent);
    settings.difficulty=difficultyId?Difficulty_Rules::from_world_id(*difficultyId):std::nullopt;
    if(difficultyPresent&&!settings.difficulty)return false;
    bool hardcorePresent=false;
    const auto hardcore=read_exact_top_unsigned(contents,"hardcore_v1",&hardcorePresent);
    if(hardcorePresent&&(!hardcore||!Hardcore_Rules::valid(*hardcore)))return false;
    settings.hardcore=static_cast<Hardcore_Rules::State>(hardcore.value_or(0));
    bool hardcoreTierPresent=false;
    const auto hardcoreTier=read_exact_top_unsigned(contents,"hardcore_tier_v1",&hardcoreTierPresent);
    if(hardcoreTierPresent&&(!hardcoreTier||!Hardcore_Rules::valid_tier(*hardcoreTier)||!Hardcore_Rules::enabled(settings.hardcore)))return false;
    settings.hardcore_tier=static_cast<Hardcore_Rules::Tier>(hardcoreTier.value_or(0));
    if(Hardcore_Rules::enabled(settings.hardcore)){
        settings.game_mode=Hardcore_Rules::mode(settings.hardcore);
        settings.difficulty=Hardcore_Rules::base_difficulty(settings.hardcore_tier);
    }
    bool deathReturnPresent=false;
    const auto deathReturn=read_exact_top_unsigned(contents,"death_return_v1",&deathReturnPresent);
    if(deathReturnPresent&&(!deathReturn||*deathReturn!=1))return false;
    settings.death_return_pending=deathReturnPresent;
    if(settings.death_return_pending&&(settings.hardcore!=Hardcore_Rules::State::Normal||
       settings.game_mode!="survival"||(settings.dimension!="nether"&&settings.dimension!="end"&&settings.dimension!="overworld")))return false;
    bool gameRulesPresent=false;
    const auto disabledRules=read_exact_top_unsigned(contents,"game_rules_disabled_v1",&gameRulesPresent);
    if(gameRulesPresent&&!disabledRules)return false;
    settings.game_rules.disabled=disabledRules.value_or(0);
    bool speedPresent=false;
    const auto speed=read_exact_top_unsigned(contents,"random_tick_speed_v1",&speedPresent);
    if(speedPresent&&!speed)return false;
    settings.game_rules.random_tick_speed=speed.value_or(World_Game_Rules::default_random_tick_speed);
    bool crammingPresent=false;
    const auto cramming=read_exact_top_unsigned(contents,"entity_cramming_v1",&crammingPresent);
    if(crammingPresent&&!cramming)return false;
    settings.game_rules.entity_cramming=cramming.value_or(World_Game_Rules::default_entity_cramming);
    bool limitedPresent=false;
    const auto limited=read_exact_top_unsigned(contents,"limited_crafting_v1",&limitedPresent);
    if(limitedPresent&&(!limited||*limited>1))return false;
    settings.game_rules.limited_crafting=limited.value_or(0)!=0;
    if(!settings.game_rules.valid())return false;
    const auto weather=read_exact_top_bounded_string(contents,"weather_v1",128);
    settings.weather_state=weather?Weather_Save::decode(std::string(*weather)):std::nullopt;
    settings.player_burn_v1=Player_Burn::State::unpack(read_exact_top_unsigned(contents,"player_burn_v1").value_or(0)).pack();
    settings.celestial_progress=read_uint32_field(contents,"celestial_progress").value_or(0);
    if (const auto dt = read_float_field(contents, "day_time")) settings.day_time = *dt;
    if (const auto dc = read_float_field(contents, "day_count")) settings.day_count = static_cast<int>(*dc);

    if (!parsed_any_field) {
        LOG_WARN("World settings file is invalid: " + m_path.string());
    }
    return parsed_any_field;
}

bool World_File::save(const World_Settings& settings) const {
    if(settings.hydrology_revision!=1&&(settings.hydrology_revision!=2||settings.generation_algorithm!=9))return false;
    if(settings.player_vitals&&!Player_Vitals::valid(*settings.player_vitals))return false;
    if(!settings.game_rules.valid()||(settings.weather_state&&!Weather_Save::valid(*settings.weather_state)))return false;
    if(settings.difficulty&&!Difficulty_Rules::world_id(*settings.difficulty))return false;
    if(!Hardcore_Rules::valid(unsigned(settings.hardcore))||!Hardcore_Rules::valid_tier(unsigned(settings.hardcore_tier))||
       (!Hardcore_Rules::enabled(settings.hardcore)&&settings.hardcore_tier!=Hardcore_Rules::Tier::Classic)||
       (Hardcore_Rules::enabled(settings.hardcore)&&(settings.game_mode!=Hardcore_Rules::mode(settings.hardcore)||
       settings.difficulty!=Hardcore_Rules::base_difficulty(settings.hardcore_tier))))return false;
    if(settings.death_return_pending&&(settings.hardcore!=Hardcore_Rules::State::Normal||
       settings.game_mode!="survival"||(settings.dimension!="nether"&&settings.dimension!="end"&&settings.dimension!="overworld")))return false;
    return Atomic_File::replace(m_path, [&](std::ostream& file) {
        file << "{\n"
             << "  \"name\": \"" << escape_json(settings.name) << "\",\n"
             << "  \"generation_folder\": \"" << escape_json(settings.generation_folder) << "\",\n"
             << "  \"seed\": " << settings.seed << ",\n"
             << "  \"generation_algorithm\": " << settings.generation_algorithm << ",\n";
        if(settings.hydrology_revision==2)file << "  \"hydrology_revision\": 2,\n";
        file << "  \"dimension\": \"" << escape_json(settings.dimension) << "\",\n"
             << "  \"biome\": \"" << escape_json(settings.biome) << "\",\n";
        if (settings.desert_cisterns) file << "  \"desert_cisterns\": 1,\n";
        file << "  \"game_mode\": \"" << escape_json(settings.game_mode) << "\",\n"
             << "  \"last_played\": \"" << escape_json(settings.last_played) << "\",\n";
        file << "  \"classic_landmarks\": " << (settings.classic_landmarks?1:0) << ",\n";
        if (settings.stone_borer_nests) file << "  \"stone_borer_nests\": 1,\n";
        if (settings.heathwatch_landmarks) file << "  \"heathwatch_landmarks\": 1,\n";
        if (settings.rift_equipment_rewards) file << "  \"rift_equipment_rewards\": 1,\n";
        if (settings.rift_shrines) file << "  \"rift_shrines\": 1,\n";
        if (settings.snow_refuges) file << "  \"snow_refuges\": 1,\n";
        if (settings.mine_broods) file << "  \"mine_broods\": 1,\n";
        if(settings.cold_families_v1)file << "  \"cold_families_v1\": 1,\n";
        if(settings.storm_raid_v1){
            file << "  \"storm_raid_v1\": 1,\n";
            const auto encoded=Storm_Raid_State::encode(settings.storm_raid);
            if(!encoded.empty())file << "  \"storm_raid_state\": \"" << encoded << "\",\n";
        }
        if(settings.bird_raids_v1){
            file << "  \"bird_raids_v1\": 1,\n";
            if(settings.bird_raid_last_day>=0)file << "  \"bird_raid_last_day\": " << settings.bird_raid_last_day << ",\n";
        }
        if (settings.web_riders_v1) {
            file << "  \"web_riders_v1\": 1,\n";
            if(settings.web_rider_last_day>=0)
                file << "  \"web_rider_last_day\": " << settings.web_rider_last_day << ",\n";
        }
        if (settings.rift_well_rooms) file << "  \"rift_well_rooms\": 1,\n";
        if (settings.ocean_salvage_halls) file << "  \"ocean_salvage_halls\": 1,\n";
        if (settings.bastion_foundry) file << "  \"bastion_foundry\": 1,\n";
        if (settings.village_night_watch) file << "  \"village_night_watch\": 1,\n";
        if (settings.marsh_hut_residents) file << "  \"marsh_hut_residents\": 1,\n";
        if (settings.rift_pass_routes) file << "  \"rift_pass_routes\": 1,\n";
        if (settings.jungle_shrine_puzzles) file << "  \"jungle_shrine_puzzles\": 1,\n";
        if (settings.has_player_position) {
            file << "  \"player_x\": " << settings.player_x << ",\n"
                 << "  \"player_y\": " << settings.player_y << ",\n"
                 << "  \"player_z\": " << settings.player_z << ",\n";
        }
        if(Hardcore_Rules::enabled(settings.hardcore))file << "  \"hardcore_v1\": " << unsigned(settings.hardcore) << ",\n";
        if(Hardcore_Rules::enabled(settings.hardcore)&&settings.hardcore_tier!=Hardcore_Rules::Tier::Classic)file << "  \"hardcore_tier_v1\": " << unsigned(settings.hardcore_tier) << ",\n";
        if(settings.difficulty)file << "  \"difficulty_v1\": " << *Difficulty_Rules::world_id(*settings.difficulty) << ",\n";
        if(settings.weather_state)file << "  \"weather_v1\": \"" << Weather_Save::encode(*settings.weather_state) << "\",\n";
        if(settings.game_rules.disabled)file << "  \"game_rules_disabled_v1\": " << settings.game_rules.disabled << ",\n";
        if(settings.game_rules.random_tick_speed!=World_Game_Rules::default_random_tick_speed)file << "  \"random_tick_speed_v1\": " << settings.game_rules.random_tick_speed << ",\n";
        if(settings.game_rules.entity_cramming!=World_Game_Rules::default_entity_cramming)file << "  \"entity_cramming_v1\": " << settings.game_rules.entity_cramming << ",\n";
        if(settings.game_rules.limited_crafting)file << "  \"limited_crafting_v1\": 1,\n";
        file << "  \"enchant_seed\": " << settings.enchant_seed << ",\n";
        file << "  \"player_absorption\": " << settings.player_absorption << ",\n";
        file << "  \"player_effects\": \"" << escape_json(settings.player_effects) << "\",\n";
        if(settings.player_vitals)file << "  \"player_vitals_v1\": \"" << Player_Vitals::encode(*settings.player_vitals) << "\",\n";
        if(settings.death_return_pending)file << "  \"death_return_v1\": 1,\n";
        if(settings.bed_respawn&&Bed_Respawn::valid(*settings.bed_respawn))
            file << "  \"bed_respawn_v1\": \"" << Bed_Respawn::encode(*settings.bed_respawn) << "\",\n";
        if(const auto active=Player_Burn::State::unpack(settings.player_burn_v1).pack())
            file << "  \"player_burn_v1\": " << active << ",\n";
        file << "  \"celestial_progress\": " << settings.celestial_progress << ",\n";
        file << "  \"day_time\": " << settings.day_time << ",\n"
             << "  \"day_count\": " << settings.day_count << "\n"
             << "}\n";

    },false); // position/day-time/last-played change during normal captures
}


std::filesystem::path World_File::get_region_path(const std::string& generation_folder) const {
    // Ключи измерений не меняются: они используются и вне хранилища чанков.
    const auto dir = m_path.parent_path() / "chunks";
    if (generation_folder == "Classic") return dir / "Terra.region";
    if (generation_folder == "nether_Classic") return dir / "Hell.region";
    if (generation_folder == "end_Classic") return dir / "Rift.region";
    return dir / (generation_folder + ".region");
}

std::shared_ptr<Region_File> World_File::open_region(const std::string& generation_folder) const {
    // Не допускаем коллизий с зарезервированными именами даже на Windows.
    std::string lower = generation_folder;
    for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (lower == "terra" || lower == "hell" || lower == "rift") {
        LOG_ERROR("World_File: reserved storage key: " + generation_folder);
        return {};
    }
    const auto path = get_region_path(generation_folder);
    const auto legacy = m_path.parent_path() / "chunks" / (generation_folder + ".region");
    return Region_File::get(path, legacy);
}

bool World_File::prepare_dimension_regions() const {
    // Получение объекта не создаёт файл: новый мир остаётся ленивым.
    return open_region("Classic") && open_region("nether_Classic") && open_region("end_Classic");
}

std::filesystem::path World_File::get_legacy_chunk_path(int chunk_x, int chunk_y, int chunk_z,
                                                        const std::string& generation_folder) const {
    const std::filesystem::path world_root = m_path.parent_path();
    return world_root / "chunks" / generation_folder /
           ("c_" + std::to_string(chunk_x) + "_" + std::to_string(chunk_y) + "_" +
            std::to_string(chunk_z) + ".bin");
}

namespace {
    // Чтение чанка в старом формате (по файлу на чанк). Оставлено только для
    // миграции: уже существующие миры не должны потеряться при обновлении.
    bool read_legacy_chunk(const std::filesystem::path& path, Chunk_Block_Grid& blocks) {
        std::ifstream file(path, std::ios::binary);
        if (!file) return false;

        char magic[4]{};
        std::uint32_t version = 0;
        std::uint32_t size_x = 0, size_y = 0, size_z = 0;
        file.read(magic, sizeof(magic));
        file.read(reinterpret_cast<char*>(&version), sizeof(version));
        file.read(reinterpret_cast<char*>(&size_x), sizeof(size_x));
        file.read(reinterpret_cast<char*>(&size_y), sizeof(size_y));
        file.read(reinterpret_cast<char*>(&size_z), sizeof(size_z));

        if (!file || std::memcmp(magic, "OPC1", 4) != 0 ||
            (version != 1 && version != 2) ||
            size_x != Config::chunk_size || size_y != Config::chunk_height ||
            size_z != Config::chunk_size) {
            return false;
        }

        if (version == 2) {
            // Старый формат: байт на воксель (id < 256).
            std::vector<std::uint8_t> payload(Chunk_Block_Grid::voxel_count);
            file.read(reinterpret_cast<char*>(payload.data()),
                      static_cast<std::streamsize>(payload.size()));
            if (!file) return false;
            std::vector<Block_ID> wide(payload.begin(), payload.end());
            blocks.assign_flat(wide.data());
            return true;
        }

        for (int y = 0; y < Config::chunk_height; ++y) {
            for (int z = 0; z < Config::chunk_size; ++z) {
                for (int x = 0; x < Config::chunk_size; ++x) {
                    std::uint16_t legacy_id = 0;
                    file.read(reinterpret_cast<char*>(&legacy_id), sizeof(legacy_id));
                    if (!file || legacy_id >= k_max_block_types) return false;
                    blocks.set(x, y, z, static_cast<Block_Types>(legacy_id));
                }
            }
        }
        return true;
    }
}

World_Chunk_Read::Result World_Chunk_Read::load(const World_File& world,int chunk_x,int chunk_y,int chunk_z,
                                                  const std::string& generation_folder,Chunk_Block_Grid& blocks,bool* procedural_cache) {
    if(procedural_cache)*procedural_cache=false;
    using Result=World_Chunk_Read::Result;
    // Modern reads use the region's own lock. The migration barrier protects
    // only the legacy-file -> region mutation, not decompression or ordinary
    // region misses. A concurrent migration can publish a modern record between
    // the first lookup and the legacy-path probe, so revalidate absence.
    auto region=world.open_region(generation_folder);
    if(!region)return Result::Unavailable;
    const Region_File::Key key{chunk_x,chunk_y,chunk_z};
    if(region->read(key,blocks,procedural_cache))return Result::Loaded;
    if(!region->confirmed_absent(key))return region->read(key,blocks,procedural_cache)
        ?Result::Loaded:Result::Unavailable;
    const auto legacy_path=world.get_legacy_chunk_path(chunk_x,chunk_y,chunk_z,generation_folder);
    std::error_code error;
    auto status=std::filesystem::symlink_status(legacy_path,error);
    const auto missing=[](const auto& st,const auto& ec){
        return ec==std::errc::no_such_file_or_directory||
            (!ec&&st.type()==std::filesystem::file_type::not_found);
    };
    if(missing(status,error)){
        if(region->confirmed_absent(key))return Result::Absent;
        return region->read(key,blocks,procedural_cache)?Result::Loaded:Result::Unavailable;
    }
    // Only actual legacy candidates contend with the coherent checkpoint.
    // Serialize two migrations of the same legacy data, and repeat both
    // lookups after acquiring the barrier: never overwrite a newer record.
    std::unique_lock migration_lock(legacy_migration_gate);
    if(region->read(key,blocks,procedural_cache))return Result::Loaded;
    if(!region->confirmed_absent(key))return Result::Unavailable;
    error.clear();
    status=std::filesystem::symlink_status(legacy_path,error);
    if(missing(status,error))return Result::Absent;
    if(error||!std::filesystem::is_regular_file(status))return Result::Unavailable;
    if(!read_legacy_chunk(legacy_path,blocks)){
        LOG_WARN("Ignoring incompatible chunk save: "+legacy_path.string());
        return Result::Unavailable;
    }
    if(region->write(key,blocks)){
        error.clear();
        std::filesystem::remove(legacy_path,error);
    }
    return Result::Loaded;
}

bool World_File::load_chunk(int chunk_x,int chunk_y,int chunk_z,
                            const std::string& generation_folder,Chunk_Block_Grid& blocks) const {
    return World_Chunk_Read::load(*this,chunk_x,chunk_y,chunk_z,generation_folder,blocks)==
        World_Chunk_Read::Result::Loaded;
}

bool World_File::save_chunk(int chunk_x, int chunk_y, int chunk_z,
                            const std::string& generation_folder,
                            const Chunk_Block_Grid& blocks) const {
    auto region = open_region(generation_folder);
    if (!region) return false;
    return region->write(Region_File::Key{chunk_x, chunk_y, chunk_z}, blocks);
}

bool World_File::flush_chunks(const std::string& generation_folder) const {
    auto region = open_region(generation_folder);
    if (region && !region->flush()) {
        LOG_ERROR("World_File: не удалось сбросить индекс чанков: " +
                  get_region_path(generation_folder).string());
        return false;
    }
    return static_cast<bool>(region);
}

bool World_File::checkpoint(const std::function<bool()>& copy) const {
    // Migration can remove a legacy file after writing its replacement region.
    // Keep the pair stable and freeze the actual region streams during the copy.
    std::unique_lock migration_lock(legacy_migration_gate);
    return Region_File::checkpoint_under(m_path.parent_path(), copy);
}

bool World_File::capture_checkpoint(const std::function<bool(Checkpoint_Region_Sources)>& capture,bool* busy) const {
    Save_Phase_Trace::Timer saveTrace("org_save_migration_phase");
    // Тот же барьер, что при явном сохранении: старый файл чанка не может
    // исчезнуть между захватом снимка региона и копированием остальных файлов.
    if(busy)*busy=false;
    std::unique_lock migration_lock(legacy_migration_gate,std::defer_lock);
    if(busy){if(!migration_lock.try_lock()){*busy=true;return false;}}
    else migration_lock.lock();
    saveTrace.mark(1);
    const bool captured=Region_File::capture_checkpoint_under(m_path.parent_path(), capture,busy);
    saveTrace.mark(2,captured);
    return captured;
}
