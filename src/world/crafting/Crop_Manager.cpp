#include "utils/configs/Config_Farming.h"
#include "world/crafting/Crop_Manager.h"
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
           (id >= int(Block_Types::Potato_Crop_0) && id <= int(Block_Types::Potato_Crop_3));
}

Crop_Kind Crop_Manager::kind_of(Block_Types type) {
    const int id = static_cast<int>(type);
    if (id >= int(Block_Types::Potato_Crop_0) && id <= int(Block_Types::Potato_Crop_3)) return Crop_Kind::Potato;
    return id >= int(Block_Types::Carrot_Crop_0) && id <= int(Block_Types::Carrot_Crop_3) ? Crop_Kind::Carrot : Crop_Kind::Wheat;
}

Block_Types Crop_Manager::crop_block(Crop_Kind kind, int stage) {
    const auto base = kind == Crop_Kind::Potato ? Block_Types::Potato_Crop_0 :
                      kind == Crop_Kind::Carrot ? Block_Types::Carrot_Crop_0 : Block_Types::Wheat_Crop_0;
    return static_cast<Block_Types>(static_cast<int>(base) + std::clamp(stage, 0, 3));
}

int Crop_Manager::stage_of(Block_Types type) {
    return is_crop_block(type) ? static_cast<int>(type) - static_cast<int>(crop_block(kind_of(type),0)) : -1;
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
    crop.total = dist(m_rng);
    crop.wet_timer = 0.0f;
    m_crops[pos] = crop;
    register_farmland(pos - glm::ivec3(0,1,0), false);
}

void Crop_Manager::remove(const glm::ivec3& pos) {
    m_crops.erase(pos);
}

bool Crop_Manager::trample(const glm::ivec3& pos, Chunk_Manager& world, std::vector<glm::ivec3>& changed) {
    if (!resident(world,pos) || !is_farmland(world.get_block_world(pos.x,pos.y,pos.z))) return false;
    const glm::ivec3 above = pos + glm::ivec3(0,1,0);
    if (!resident(world,above)) return false;
    if (!world.set_block_world(pos.x,pos.y,pos.z,Block_Types::Dirt)) return false;
    changed.push_back(pos);
    m_soils.erase(pos);
    if (is_crop_block(world.get_block_world(above.x,above.y,above.z)) &&
        world.set_block_world(above.x,above.y,above.z,Block_Types::Air)) {
        m_crops.erase(above);
        changed.push_back(above);
    }
    return true;
}

Crop_Manager::Compost_Result Crop_Manager::use_composter(const glm::ivec3& pos, Block_Types held, Chunk_Manager& world) {
    if (!resident(world,pos) || world.get_block_world(pos.x,pos.y,pos.z) != Block_Types::Composter)
        return Compost_Result::Ignored;
    const int level = Farming_Rules::composter_level(world.get_block_meta_world(pos.x,pos.y,pos.z));
    if (level == 8) {
        if (!world.set_block_meta_world(pos.x,pos.y,pos.z,0)) return Compost_Result::Ignored;
        m_composters.erase(pos);
        return Compost_Result::Collected;
    }
    if (level == 7) {
        // Восстанавливаем отсчёт для компостера из старого мира, если таймер отсутствует.
        m_composters.try_emplace(pos, Farming_Rules::composter_ready_seconds);
        return Compost_Result::Ignored;
    }
    const float probability = Farming_Rules::compost_probability(held);
    if (probability <= 0.f) return Compost_Result::Ignored;
    const bool grows = level == 0 || std::uniform_real_distribution<float>(0.f,1.f)(m_rng) < probability;
    if (grows) {
        const int next = level + 1;
        if (!world.set_block_meta_world(pos.x,pos.y,pos.z,static_cast<uint8_t>(next)))
            return Compost_Result::Ignored;
        if (next == 7) m_composters[pos] = Farming_Rules::composter_ready_seconds;
    }
    return Compost_Result::Fed; // Компостируемый предмет расходуется даже при неудачном броске.
}

bool Crop_Manager::fertilize(const glm::ivec3& pos, Chunk_Manager& world) {
    const auto below = pos - glm::ivec3(0,1,0);
    if (!resident(world,pos) || !resident(world,below)) return false;
    const auto here = world.get_block_world(pos.x,pos.y,pos.z);
    if (!is_crop_block(here) || is_mature(here) ||
        !is_farmland(world.get_block_world(below.x,below.y,below.z))) return false;
    const auto kind = kind_of(here);
    const int next = std::min(3,stage_of(here)+std::uniform_int_distribution<int>(1,2)(m_rng));
    if (!world.set_block_world(pos.x,pos.y,pos.z,crop_block(kind,next))) return false;
    if (next==3) { remove(pos); return true; }
    if (!m_crops.contains(pos) || m_crops.at(pos).kind!=kind) plant(pos,kind);
    auto& crop=m_crops.at(pos);
    crop.progress=std::max(crop.progress,crop.total*float(next)/4.f);
    return true;
}

void Crop_Manager::update(float delta_time, Chunk_Manager& world, std::vector<glm::ivec3>& changed, bool raining) {
    if (!std::isfinite(delta_time) || delta_time<=0.f) return;
    static const float debug_speed = [] {
        const char* v = std::getenv("OPTICRAFT_CROP_SPEED");
        return v ? std::clamp(static_cast<float>(std::atof(v)),1.f,1000.f) : 1.f;
    }();
    const float simulation_time = delta_time * debug_speed;

    // Грядка живёт независимо от посевов: пустое поле сохраняет влагу и высыхает.
    for (auto it=m_soils.begin();it!=m_soils.end();) {
        const glm::ivec3 pos=it->first;
        Soil& soil=it->second;
        if (!resident(world,pos) || !resident(world,pos+glm::ivec3(0,1,0))) { ++it; continue; }
        soil.check_left-=simulation_time;
        if (soil.check_left>0.f) {++it;continue;}
        const Block_Types block=world.get_block_world(pos.x,pos.y,pos.z);
        if (!is_farmland(block) || block==Block_Types::Wild_Farmland) {it=m_soils.erase(it);continue;}
        // Интервал ограничивает число проверок воды, а не время симуляции: ускоренные тесты
        // могут в одном обновлении высушить грядку, но скан воды остаётся один.
        const float elapsed = Farming_Rules::soil_check_seconds + std::max(0.f,-soil.check_left);
        soil.check_left = Farming_Rules::soil_check_seconds;
        const auto above=pos+glm::ivec3(0,1,0);
        const bool has_crop=is_crop_block(world.get_block_world(above.x,above.y,above.z));
        const bool rainfall = raining && ((world.get_packed_light_world(above.x,above.y,above.z)>>4u)&15u)==15u;
        const bool hydrated = rainfall || has_water_nearby(world,pos);
        if (hydrated) {soil.moisture=7;soil.dry_age=0.f;}
        else {
            soil.moisture=static_cast<uint8_t>(std::max(0,int(soil.moisture)-
                std::max(1,int(elapsed/Farming_Rules::soil_dry_step_seconds))));
            if (soil.moisture==0 && !has_crop) soil.dry_age += elapsed;
            else soil.dry_age=0.f;
        }
        if (soil.moisture==0 && !has_crop && soil.dry_age>=Farming_Rules::empty_soil_decay_seconds) {
            if (world.set_block_world(pos.x,pos.y,pos.z,Block_Types::Dirt)) {
                changed.push_back(pos);
                it=m_soils.erase(it);
                continue;
            }
        }
        const Block_Types wanted=soil.moisture>0 ? Block_Types::Farmland_Wet : Block_Types::Farmland;
        if (block!=wanted && world.set_block_world(pos.x,pos.y,pos.z,wanted)) changed.push_back(pos);
        ++it;
    }

    for (auto it=m_composters.begin();it!=m_composters.end();) {
        const glm::ivec3 p=it->first;
        if (!resident(world,p)) {++it;continue;}
        if (world.get_block_world(p.x,p.y,p.z)!=Block_Types::Composter ||
            Farming_Rules::composter_level(world.get_block_meta_world(p.x,p.y,p.z))!=7) {
            it=m_composters.erase(it);continue;
        }
        it->second-=delta_time;
        if (it->second<=0.f) {
            if (world.set_block_meta_world(p.x,p.y,p.z,8)) {changed.push_back(p);it=m_composters.erase(it);continue;}
        }
        ++it;
    }

    for (auto it=m_crops.begin();it!=m_crops.end();) {
        const glm::ivec3 pos=it->first;
        Crop& crop=it->second;
        const glm::ivec3 below=pos-glm::ivec3(0,1,0);
        if (!resident(world,pos) || !resident(world,below)) {++it;continue;}
        const Block_Types here=world.get_block_world(pos.x,pos.y,pos.z);
        const Block_Types support=world.get_block_world(below.x,below.y,below.z);
        if (!is_crop_block(here) || kind_of(here)!=crop.kind) {it=m_crops.erase(it);continue;}
        if (!is_farmland(support)) {
            // Нельзя оставлять невидимый росток на воздухе. Удаление урожая здесь
            // проводится без дропа; обычный сбор игроком идёт через Game::handle_crop_harvest.
            if (world.set_block_world(pos.x,pos.y,pos.z,Block_Types::Air)) {
                changed.push_back(pos);it=m_crops.erase(it);continue;
            }
            ++it;continue;
        }
        if (is_mature(here)) {it=m_crops.erase(it);continue;}
        if (!Farming_Rules::can_grow(world.get_packed_light_world(pos.x,pos.y,pos.z))) {++it;continue;}
        // Грядка без отдельной записи тоже активируется после загрузки старого мира.
        if (!m_soils.contains(below) && support!=Block_Types::Wild_Farmland)
            register_farmland(below,support==Block_Types::Farmland_Wet);
        const bool wet=support==Block_Types::Farmland_Wet || support==Block_Types::Wild_Farmland;
        crop.progress += simulation_time * (wet ? Config::crop_wet_growth_multiplier : 1.0f);
        const int stage = crop.progress>=crop.total ? 3 : std::clamp(int(crop.progress/crop.total*4.f),0,3);
        if (stage>stage_of(here) && world.set_block_world(pos.x,pos.y,pos.z,crop_block(crop.kind,stage))) {
            changed.push_back(pos);
            if (stage==3) {it=m_crops.erase(it);continue;}
        }
        ++it;
    }
}

std::string Crop_Manager::serialize() const {
    std::ostringstream out;
    out.precision(9);
    // Старые строки без префикса не меняем — файлы Roadmap I по-прежнему читаются.
    for (const auto& [pos, crop] : m_crops)
        out << pos.x << ' ' << pos.y << ' ' << pos.z << ' ' << int(crop.kind) << ' '
            << crop.progress << ' ' << crop.total << '\n';
    for (const auto& [pos, soil] : m_soils)
        out << "F " << pos.x << ' ' << pos.y << ' ' << pos.z << ' ' << int(soil.moisture) << ' '
            << soil.check_left << ' ' << soil.dry_age << '\n';
    for (const auto& [pos, timer] : m_composters)
        out << "M " << pos.x << ' ' << pos.y << ' ' << pos.z << ' ' << timer << '\n';
    return out.str();
}

void Crop_Manager::deserialize(const std::string& text) {
    clear();
    std::istringstream input(text);
    std::string line;
    while (std::getline(input,line)) {
        if (line.size()>256 || line.empty()) continue;
        std::istringstream in(line);
        std::string kind;
        if (!(in>>kind)) continue;
        glm::ivec3 pos{};
        if (kind=="F") {
            int moisture=0;float check=0.f,dry=0.f;
            if (!(in>>pos.x>>pos.y>>pos.z>>moisture>>check>>dry) || !valid_position(pos) ||
                moisture<0 || moisture>7 || !std::isfinite(check) || !std::isfinite(dry) ||
                check < -1000.f || check>1000.f || dry<0.f || dry>86400.f) continue;
            m_soils[pos]=Soil{static_cast<uint8_t>(moisture),check,dry};
        } else if (kind=="M") {
            float remaining=0.f;
            if (!(in>>pos.x>>pos.y>>pos.z>>remaining) || !valid_position(pos) ||
                !std::isfinite(remaining) || remaining<=0.f || remaining>10.f) continue;
            m_composters[pos]=remaining;
        } else {
            // Первое поле прежнего файла — числовая координата X.
            int x=0;
            try {size_t consumed=0;x=std::stoi(kind,&consumed);if(consumed!=kind.size())continue;}
            catch (...) {continue;}
            pos.x=x;
            int crop_kind=0;float progress=0.f,total=0.f;
            if (!(in>>pos.y>>pos.z>>crop_kind>>progress>>total) || !valid_position(pos) ||
                crop_kind<0 || crop_kind>2 || !std::isfinite(progress) || !std::isfinite(total) ||
                progress<0.f || progress>86400.f || total<1.f || total>86400.f) continue;
            Crop crop;
            crop.kind=static_cast<Crop_Kind>(crop_kind);
            crop.progress=progress;
            crop.total=total;
            m_crops[pos]=crop;
        }
    }
}
