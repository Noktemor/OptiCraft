#include "utils/configs/Config_Farming.h"
#include "world/crafting/Crop_Manager.h"
#include "world/crafting/Sapling_Manager.h"
#include "world/chunks/Chunk_Manager.h"
#include "utils/logging/Logger.h"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <cstdlib>

namespace {
// Проверяем загрузку без синхронной генерации мира: полевые работы никогда не запрашивают чанки.
bool resident(const Chunk_Manager& world, glm::ivec3 p) {
    const auto c = world.get_chunk_coords_for_world(p.x, p.y, p.z);
    return world.is_chunk_loaded(c.x, c.y, c.z);
}
bool valid_position(glm::ivec3 p) {
    return std::abs(static_cast<long long>(p.x)) <= 10000000 &&
           std::abs(static_cast<long long>(p.z)) <= 10000000 &&
           p.y >= Config::world_min_y && p.y <= Config::world_max_y;
}
}

Crop_Manager::Crop_Manager() : m_rng(std::random_device{}()) {}

bool Crop_Manager::is_crop_block(Block_Types type) {
    const int id = static_cast<int>(type);
    return (id >= int(Block_Types::Wheat_Crop_0) && id <= int(Block_Types::Carrot_Crop_3)) ||
           (id >= int(Block_Types::Potato_Crop_0) && id <= int(Block_Types::Potato_Crop_3)) ||
           (id >= int(Block_Types::Pumpkin_Stem_0) && id <= int(Block_Types::Melon_Stem_3));
}

Crop_Kind Crop_Manager::kind_of(Block_Types type) {
    const int id = static_cast<int>(type);
    if (id >= int(Block_Types::Pumpkin_Stem_0) && id <= int(Block_Types::Pumpkin_Stem_3)) return Crop_Kind::Pumpkin;
    if (id >= int(Block_Types::Melon_Stem_0) && id <= int(Block_Types::Melon_Stem_3)) return Crop_Kind::Melon;
    if (id >= int(Block_Types::Potato_Crop_0) && id <= int(Block_Types::Potato_Crop_3)) return Crop_Kind::Potato;
    return id >= int(Block_Types::Carrot_Crop_0) && id <= int(Block_Types::Carrot_Crop_3) ? Crop_Kind::Carrot : Crop_Kind::Wheat;
}

Block_Types Crop_Manager::crop_block(Crop_Kind kind, int stage) {
    const auto base = kind == Crop_Kind::Melon ? Block_Types::Melon_Stem_0 :
                      kind == Crop_Kind::Pumpkin ? Block_Types::Pumpkin_Stem_0 :
                      kind == Crop_Kind::Potato ? Block_Types::Potato_Crop_0 :
                      kind == Crop_Kind::Carrot ? Block_Types::Carrot_Crop_0 : Block_Types::Wheat_Crop_0;
    return static_cast<Block_Types>(static_cast<int>(base) + std::clamp(stage, 0, 3));
}

int Crop_Manager::stage_of(Block_Types type) {
    return is_crop_block(type) ? static_cast<int>(type) - static_cast<int>(crop_block(kind_of(type),0)) : -1;
}

std::optional<Crop_Kind> Crop_Manager::seed_kind(Block_Types item) noexcept {
    switch(item){
    case Block_Types::Wheat_Seeds:return Crop_Kind::Wheat;
    case Block_Types::Carrot:return Crop_Kind::Carrot;
    case Block_Types::Potato:return Crop_Kind::Potato;
    case Block_Types::Pumpkin_Seeds:return Crop_Kind::Pumpkin;
    case Block_Types::Melon_Seeds:return Crop_Kind::Melon;
    default:return {};
    }
}

bool Crop_Manager::is_farmland(Block_Types type) {
    return type == Block_Types::Farmland || type == Block_Types::Farmland_Wet || type == Block_Types::Wild_Farmland;
}

bool Crop_Manager::has_water_nearby(const Chunk_Manager& world, const glm::ivec3& pos) {
    constexpr int r = Config::farmland_water_radius;
    // Java-правило: квадрат 9×9, вода в том же Y либо на один блок выше (не ниже).
    // Не читаем выгруженные чанки; край поля не вызывает генерацию.
    for (int dy = 0; dy <= 1; ++dy) {
        for (int dz = -r; dz <= r; ++dz) {
            for (int dx = -r; dx <= r; ++dx) {
                const glm::ivec3 at = pos + glm::ivec3(dx,dy,dz);
                if (resident(world, at) && world.get_block_world(at.x, at.y, at.z) == Block_Types::Water)
                    return true;
            }
        }
    }
    return false;
}

void Crop_Manager::register_farmland(const glm::ivec3& pos, bool initially_wet) {
    if (!valid_position(pos)) return;
    auto [it, created] = m_soils.try_emplace(pos);
    if (created && initially_wet) it->second.moisture = 7;
    it->second.check_left = 0.f;
}

void Crop_Manager::plant(const glm::ivec3& pos, Crop_Kind kind) {
    std::uniform_real_distribution<float> dist(Config::crop_grow_seconds_min, Config::crop_grow_seconds_max);
    Crop crop;
    crop.kind = kind;
    auto [it, inserted] = m_crops.try_emplace(pos);
    try { register_farmland(pos - glm::ivec3(0,1,0), false); }
    catch (...) { if (inserted) m_crops.erase(pos); throw; }
    crop.total = dist(m_rng);
    it->second = crop;
}

bool Crop_Manager::plant_world(const glm::ivec3& pos, Crop_Kind kind, Chunk_Manager& world) {
    if (!valid_position(pos) || pos.y <= Config::world_min_y) return false;
    const auto below=pos-glm::ivec3(0,1,0);
    if (!resident(world,pos) || !resident(world,below)) return false;
    const auto soil=world.get_block_world(below.x,below.y,below.z);
    const auto old=world.get_block_world(pos.x,pos.y,pos.z);
    if ((soil!=Block_Types::Farmland && soil!=Block_Types::Farmland_Wet) ||
        is_crop_block(old) || Sapling_Manager::is_sapling(old) || m_crops.contains(pos) ||
        (old!=Block_Types::Air && (get_block_props(old).is_solid || get_block_props(old).state==Block_State::Liquid))) return false;
    bool crop_added=false, soil_added=false;
    try {
        const std::vector<std::pair<glm::ivec3,Block_Types>> writes{{pos,crop_block(kind,0)}};
        std::vector<glm::ivec3> changed;
        crop_added=m_crops.try_emplace(pos).second;
        soil_added=m_soils.try_emplace(below).second;
        Crop crop; crop.kind=kind;
        auto rng=m_rng;
        crop.total=std::uniform_real_distribution<float>(Config::crop_grow_seconds_min,Config::crop_grow_seconds_max)(rng);
        // The structure setter returns false only before committing primary data;
        // secondary failures are retained in the owner's edit journal.
        if (world.set_structure_blocks_world(writes,changed)) {
            m_crops.at(pos)=crop;
            auto& state=m_soils.at(below);
            if (soil_added && soil==Block_Types::Farmland_Wet) state.moisture=7;
            state.check_left=0.f;
            m_rng=rng;
            return true;
        }
    } catch (const std::bad_alloc&) {}
    if (crop_added) m_crops.erase(pos);
    if (soil_added) m_soils.erase(below);
    return false;
}

bool Crop_Manager::till_world(const glm::ivec3& pos, Block_Types farmland, Chunk_Manager& world, bool clear_above) {
    if (!valid_position(pos) || !resident(world,pos) ||
        (farmland!=Block_Types::Farmland && farmland!=Block_Types::Farmland_Wet)) return false;
    const auto old=world.get_block_world(pos.x,pos.y,pos.z);
    if (old!=Block_Types::Dirt && old!=Block_Types::Grass && old!=Block_Types::Air) return false;
    const auto above=pos+glm::ivec3(0,1,0);
    if (clear_above && (!valid_position(above) || !resident(world,above) || m_crops.contains(above))) return false;
    if (clear_above) {
        const auto cover=world.get_block_world(above.x,above.y,above.z);
        if (is_crop_block(cover) || Sapling_Manager::is_sapling(cover) ||
            (cover!=Block_Types::Air && (get_block_props(cover).is_solid || get_block_props(cover).state==Block_State::Liquid))) return false;
    }
    bool added=false;
    try {
        std::vector<std::pair<glm::ivec3,Block_Types>> writes{{pos,farmland}};
        if (clear_above) writes.emplace_back(above,Block_Types::Air);
        std::vector<glm::ivec3> changed;
        added=m_soils.try_emplace(pos).second;
        if (world.set_structure_blocks_world(writes,changed)) {
            auto& state=m_soils.at(pos);
            if (added && farmland==Block_Types::Farmland_Wet) state.moisture=7;
            state.check_left=0.f;
            return true;
        }
    } catch (const std::bad_alloc&) {}
    if (added) m_soils.erase(pos);
    return false;
}

void Crop_Manager::remove(const glm::ivec3& pos) {
    m_crops.erase(pos);
}

bool Crop_Manager::trample(const glm::ivec3& pos, Chunk_Manager& world, std::vector<glm::ivec3>& changed) {
    if (!valid_position(pos) || !resident(world,pos) || !is_farmland(world.get_block_world(pos.x,pos.y,pos.z))) return false;
    const glm::ivec3 above = pos + glm::ivec3(0,1,0);
    if (!valid_position(above) || !resident(world,above)) return false;
    const bool has_crop=is_crop_block(world.get_block_world(above.x,above.y,above.z));
    try {
        std::vector<std::pair<glm::ivec3,Block_Types>> writes{{pos,Block_Types::Dirt}};
        if (has_crop) writes.emplace_back(above,Block_Types::Air);
        // The setter reserves the output and journals secondary effects before
        // committing either cell. Erasing plant records afterwards cannot allocate.
        if (!world.set_structure_blocks_world(writes,changed)) return false;
    } catch (const std::bad_alloc&) { return false; }
    m_soils.erase(pos);
    if (has_crop) m_crops.erase(above);
    return true;
}

Crop_Manager::Compost_Result Crop_Manager::use_composter(const glm::ivec3& pos, Block_Types held, Chunk_Manager& world) {
    if (!valid_position(pos) || !resident(world,pos) || world.get_block_world(pos.x,pos.y,pos.z) != Block_Types::Composter)
        return Compost_Result::Ignored;
    const int level = Farming_Rules::composter_level(world.get_block_meta_world(pos.x,pos.y,pos.z));
    if (level == 8) {
        try {
            if (!world.set_plant_block_world(pos,Block_Types::Composter,0)) return Compost_Result::Ignored;
        } catch (const std::bad_alloc&) { return Compost_Result::Ignored; }
        m_composters.erase(pos);
        return Compost_Result::Collected;
    }
    if (level == 7) {
        try { m_composters.try_emplace(pos, Farming_Rules::composter_ready_seconds); }
        catch (const std::bad_alloc&) {}
        return Compost_Result::Ignored;
    }
    const float probability = Farming_Rules::compost_probability(held);
    if (probability <= 0.f) return Compost_Result::Ignored;
    auto rng=m_rng;
    const bool grows = level == 0 || std::uniform_real_distribution<float>(0.f,1.f)(rng) < probability;
    bool inserted=false;
    try {
        if (grows) {
            const int next=level+1;
            if (next==7) inserted=m_composters.try_emplace(pos,Farming_Rules::composter_ready_seconds).second;
            if (!world.set_plant_block_world(pos,Block_Types::Composter,static_cast<uint8_t>(next))) {
                if (inserted) m_composters.erase(pos);
                return Compost_Result::Ignored;
            }
            if (next==7) m_composters.at(pos)=Farming_Rules::composter_ready_seconds;
        }
    } catch (const std::bad_alloc&) {
        if (inserted) m_composters.erase(pos);
        return Compost_Result::Ignored;
    }
    m_rng=rng;
    return Compost_Result::Fed; // Расход даже при неудачном броске, но не при отказе записи.
}

bool Crop_Manager::fertilize(const glm::ivec3& pos, Chunk_Manager& world) {
    if (!valid_position(pos) || pos.y<=Config::world_min_y) return false;
    const auto below = pos - glm::ivec3(0,1,0);
    if (!resident(world,pos) || !resident(world,below)) return false;
    const auto here = world.get_block_world(pos.x,pos.y,pos.z);
    const auto soil=world.get_block_world(below.x,below.y,below.z);
    if (!is_crop_block(here) || is_mature(here) || !is_farmland(soil)) return false;
    const auto kind = kind_of(here);
    auto rng=m_rng;
    const int next = std::min(3,stage_of(here)+std::uniform_int_distribution<int>(1,2)(rng));
    bool crop_added=false, soil_added=false;
    try {
        const std::vector<std::pair<glm::ivec3,Block_Types>> writes{{pos,crop_block(kind,next)}};
        std::vector<glm::ivec3> changed;
        Crop prepared;
        bool reset=false;
        const bool keep=next!=3||fruit_of(kind)!=Block_Types::Air;
        if (keep) {
            auto [it,inserted]=m_crops.try_emplace(pos);
            crop_added=inserted;
            reset=inserted || it->second.kind!=kind;
            if (reset) {
                prepared.kind=kind;
                prepared.total=std::uniform_real_distribution<float>(Config::crop_grow_seconds_min,Config::crop_grow_seconds_max)(rng);
                soil_added=m_soils.try_emplace(below).second;
            } else prepared=it->second;
            prepared.progress=next==3?prepared.total:std::max(prepared.progress,prepared.total*float(next)/4.f);
        }
        if (world.set_structure_blocks_world(writes,changed)) {
            if (!keep) m_crops.erase(pos);
            else {
                m_crops.at(pos)=prepared;
                if (reset) {
                    auto& state=m_soils.at(below);
                    if (soil_added && soil==Block_Types::Farmland_Wet) state.moisture=7;
                    state.check_left=0.f;
                }
            }
            m_rng=rng;
            return true;
        }
    } catch (const std::bad_alloc&) {}
    if (crop_added) m_crops.erase(pos);
    if (soil_added) m_soils.erase(below);
    return false;
}

void Crop_Manager::update(float delta_time, Chunk_Manager& world, std::vector<glm::ivec3>& changed,
                          bool raining,const std::function<bool(glm::ivec3)>& blocked) {
    if (!std::isfinite(delta_time) || delta_time<=0.f) return;
    static const float debug_speed = [] {
        const char* v = std::getenv("OPTICRAFT_CROP_SPEED");
        const float speed=v?static_cast<float>(std::atof(v)):1.f;
        return std::isfinite(speed)?std::clamp(speed,1.f,1000.f):1.f;
    }();
    const float simulation_time = std::min(delta_time * debug_speed,86400.f);
    // Reserve the output before committing, then append without allocation.
    // The journal retains any secondary effects that cannot finish immediately.
    auto apply=[&](glm::ivec3 p,Block_Types type,uint8_t meta=0) {
        try {
            if (changed.size()==changed.capacity()) changed.reserve(changed.size()+1+changed.size()/2);
            if (!world.set_plant_block_world(p,type,meta)) return false;
            changed.push_back(p);
            return true;
        } catch (const std::bad_alloc&) { return false; }
    };

    // Грядка живёт независимо от посевов: пустое поле сохраняет влагу и высыхает.
    m_soils.resident_positions(world, m_active_positions);
    for (const glm::ivec3& pos : m_active_positions) {
        auto it=m_soils.find(pos);
        if (it==m_soils.end()) continue;
        Soil& soil=it->second;
        if (!resident(world,pos) || !resident(world,pos+glm::ivec3(0,1,0))) { continue; }
        soil.check_left=std::max(-1000.f,soil.check_left-simulation_time);
        if (soil.check_left>0.f) {continue;}
        const Block_Types block=world.get_block_world(pos.x,pos.y,pos.z);
        if (!is_farmland(block) || block==Block_Types::Wild_Farmland) {m_soils.erase(pos);continue;}
        // Интервал ограничивает число проверок воды, а не время симуляции: ускоренные тесты
        // могут в одном обновлении высушить грядку, но скан воды остаётся один.
        const float elapsed = Farming_Rules::soil_check_seconds + std::max(0.f,-soil.check_left);
        Soil next=soil;
        next.check_left = Farming_Rules::soil_check_seconds;
        const auto above=pos+glm::ivec3(0,1,0);
        const bool has_crop=is_crop_block(world.get_block_world(above.x,above.y,above.z));
        const bool rainfall = raining && ((world.get_packed_light_world(above.x,above.y,above.z)>>4u)&15u)==15u;
        const bool hydrated = rainfall || has_water_nearby(world,pos);
        if (hydrated) {next.moisture=7;next.dry_age=0.f;}
        else {
            next.moisture=static_cast<uint8_t>(std::max(0,int(next.moisture)-
                std::max(1,int(elapsed/Farming_Rules::soil_dry_step_seconds))));
            if (next.moisture==0 && !has_crop) next.dry_age=std::min(86400.f,next.dry_age+elapsed);
            else next.dry_age=0.f;
        }
        if (next.moisture==0 && !has_crop && next.dry_age>=Farming_Rules::empty_soil_decay_seconds) {
            if (apply(pos,Block_Types::Dirt)) m_soils.erase(pos);
            continue; // Keep elapsed time and retry, not a partially changed soil.
        }
        const Block_Types wanted=next.moisture>0 ? Block_Types::Farmland_Wet : Block_Types::Farmland;
        if (block==wanted || apply(pos,wanted)) soil=next;
    }

    m_composters.resident_positions(world, m_active_positions);
    for (const glm::ivec3& p : m_active_positions) {
        auto it=m_composters.find(p);
        if (it==m_composters.end()) continue;
        if (!resident(world,p)) {continue;}
        if (world.get_block_world(p.x,p.y,p.z)!=Block_Types::Composter ||
            Farming_Rules::composter_level(world.get_block_meta_world(p.x,p.y,p.z))!=7) {
            m_composters.erase(p);continue;
        }
        it->second=std::max(0.f,it->second-delta_time);
        if (it->second<=0.f) {
            if (apply(p,Block_Types::Composter,8)) {m_composters.erase(p);continue;}
        }
    }

    m_crops.resident_positions(world, m_active_positions);
    for (const glm::ivec3& pos : m_active_positions) {
        auto it=m_crops.find(pos);
        if (it==m_crops.end()) continue;
        Crop& crop=it->second;
        const glm::ivec3 below=pos-glm::ivec3(0,1,0);
        if (!resident(world,pos) || !resident(world,below)) {continue;}
        const Block_Types here=world.get_block_world(pos.x,pos.y,pos.z);
        const Block_Types support=world.get_block_world(below.x,below.y,below.z);
        if (!is_crop_block(here) || kind_of(here)!=crop.kind) {m_crops.erase(pos);continue;}
        if (!is_farmland(support)) {
            // Нельзя оставлять невидимый росток на воздухе. Удаление урожая здесь
            // проводится без дропа; обычный сбор игроком идёт через Game::handle_crop_harvest.
            if (apply(pos,Block_Types::Air)) {m_crops.erase(pos);continue;}
            continue;
        }
        const auto fruit=fruit_of(crop.kind);
        if(is_mature(here)){
            if(fruit==Block_Types::Air){m_crops.erase(pos);continue;}
            crop.fruit_wait=std::max(0.f,crop.fruit_wait-simulation_time);
            if(crop.fruit_wait>0.f)continue;
            crop.fruit_wait=Gourd_Rules::retry_seconds;
            if(!Farming_Rules::can_grow(world.get_packed_light_world(pos.x,pos.y,pos.z)))continue;
            constexpr std::array<glm::ivec3,4> dirs{{{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}}};
            std::array<Gourd_Rules::Neighbor,4> cells{};
            for(unsigned i=0;i<cells.size();++i){
                const auto next=pos+dirs[i],soil=next-glm::ivec3(0,1,0);
                if(!valid_position(soil)||!resident(world,next)||!resident(world,soil))continue;
                cells[i]={world.get_block_world(next.x,next.y,next.z),world.get_block_world(soil.x,soil.y,soil.z),
                          true,blocked&&blocked(next)};
            }
            const auto dir=Gourd_Rules::select(cells,fruit,m_rng()&3u);
            if(dir&&apply(pos+dirs[*dir],fruit)){
                crop.fruit_wait=Gourd_Rules::fruit_wait_seconds;
                if(std::getenv("OPTICRAFT_CMDFILE")){
                    const auto at=pos+dirs[*dir];
                    LOG_INFO("[Gourd] "+get_block_props(fruit).name+" "+std::to_string(at.x)+" "+
                        std::to_string(at.y)+" "+std::to_string(at.z));
                }
            }
            continue;
        }
        if (!Farming_Rules::can_grow(world.get_packed_light_world(pos.x,pos.y,pos.z))) {continue;}
        // Грядка без отдельной записи тоже активируется после загрузки старого мира.
        if (!m_soils.contains(below) && support!=Block_Types::Wild_Farmland) {
            try { register_farmland(below,support==Block_Types::Farmland_Wet); }
            catch (const std::bad_alloc&) { continue; }
        }
        const bool wet=support==Block_Types::Farmland_Wet || support==Block_Types::Wild_Farmland;
        crop.progress = std::min(crop.total,crop.progress + simulation_time * (wet ? Config::crop_wet_growth_multiplier : 1.0f));
        const int stage = crop.progress>=crop.total ? 3 : std::clamp(int(crop.progress/crop.total*4.f),0,3);
        if (stage>stage_of(here) && apply(pos,crop_block(crop.kind,stage))) {
            if (stage==3&&fruit==Block_Types::Air) {m_crops.erase(pos);continue;}
        }
    }
}

std::string Crop_Manager::serialize() const {
    std::ostringstream out;
    out.precision(9);
    // Старые строки без префикса не меняем — файлы Roadmap I по-прежнему читаются.
    for (const auto& [pos, crop] : m_crops){
        out << pos.x << ' ' << pos.y << ' ' << pos.z << ' ' << int(crop.kind) << ' '
            << crop.progress << ' ' << crop.total;
        if(fruit_of(crop.kind)!=Block_Types::Air)out<<' '<<crop.fruit_wait;
        out<<'\n';
    }
    for (const auto& [pos, soil] : m_soils)
        out << "F " << pos.x << ' ' << pos.y << ' ' << pos.z << ' ' << int(soil.moisture) << ' '
            << soil.check_left << ' ' << soil.dry_age << '\n';
    for (const auto& [pos, timer] : m_composters)
        out << "M " << pos.x << ' ' << pos.y << ' ' << pos.z << ' ' << timer << '\n';
    return out.str();
}

void Crop_Manager::deserialize(const std::string& text) {
    decltype(m_crops) crops;
    decltype(m_soils) soils;
    decltype(m_composters) composters;
    std::istringstream input(text);
    input.exceptions(std::ios::badbit);
    std::string line;
    while (std::getline(input,line)) {
        if (line.size()>256 || line.empty()) continue;
        std::istringstream in(line);
        in.exceptions(std::ios::badbit);
        std::string kind;
        if (!(in>>kind)) continue;
        glm::ivec3 pos{};
        if (kind=="F") {
            int moisture=0;float check=0.f,dry=0.f;
            if (!(in>>pos.x>>pos.y>>pos.z>>moisture>>check>>dry) || !valid_position(pos) ||
                moisture<0 || moisture>7 || !std::isfinite(check) || !std::isfinite(dry) ||
                check < -1000.f || check>1000.f || dry<0.f || dry>86400.f) continue;
            soils[pos]=Soil{static_cast<uint8_t>(moisture),check,dry};
        } else if (kind=="M") {
            float remaining=0.f;
            if (!(in>>pos.x>>pos.y>>pos.z>>remaining) || !valid_position(pos) ||
                !std::isfinite(remaining) || remaining<0.f || remaining>10.f) continue;
            composters[pos]=remaining;
        } else {
            // Первое поле прежнего файла — числовая координата X.
            int x=0;
            try {size_t consumed=0;x=std::stoi(kind,&consumed);if(consumed!=kind.size())continue;}
            catch (const std::invalid_argument&) {continue;}
            catch (const std::out_of_range&) {continue;}
            pos.x=x;
            int crop_kind=0;float progress=0.f,total=0.f;
            if (!(in>>pos.y>>pos.z>>crop_kind>>progress>>total) || !valid_position(pos) ||
                crop_kind<0 || crop_kind>int(Crop_Kind::Melon) || !std::isfinite(progress) || !std::isfinite(total) ||
                progress<0.f || progress>86400.f || total<1.f || total>86400.f) continue;
            Crop crop;
            crop.kind=static_cast<Crop_Kind>(crop_kind);
            crop.progress=progress;
            crop.total=total;
            if(fruit_of(crop.kind)!=Block_Types::Air){
                in>>std::ws;
                if(!in.eof()&&(!(in>>crop.fruit_wait)||!std::isfinite(crop.fruit_wait)||
                    crop.fruit_wait<0||crop.fruit_wait>Gourd_Rules::fruit_wait_seconds))continue;
            }
            crops[pos]=crop;
        }
    }
    m_crops = std::move(crops);
    m_soils = std::move(soils);
    m_composters = std::move(composters);
}
