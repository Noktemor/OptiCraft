// Fluid_Simulator — растекание жидкостей по правилам Minecraft (Java Edition).
//
//  * Жидкость — обычный блок (state == Liquid в blocks.json), а её уровень лежит в метаданных
//    блока (см. Block_Meta::fluid_*): 0 = источник, 1..7 = течение (7 — самая тонкая струйка),
//    бит 0x08 = падающая вода. Море из генератора мира — источники с meta = 0, поэтому
//    метаданных не хранит.
//  * Симуляция по тикам (1 тик = Config::fluid_tick_seconds): клетка, рядом с которой что-то
//    изменилось, ставит себе отложенный тик через fluid_tick_delay (вода — 5 тиков). Тик
//    пересчитывает уровень клетки из соседей и растекает жидкость дальше. Ничего не
//    пересчитывается, пока не было изменений, поэтому спокойное море почти ничего не стоит.
//  * Правила (как в FlowingFluid): вода сначала течёт вниз; если снизу твёрдый блок —
//    растекается в стороны, предпочитая направление к ближайшему обрыву (поиск до
//    fluid_slope_distance блоков); каждый шаг в сторону теряет fluid_drop_off уровней; из двух
//    соседних источников над твёрдым блоком или источником получается новый источник;
//    без питания течение отступает.
//  * Чанки, которые не загружены, не симулируются, а жидкость считает их стеной.
#ifndef OPTICRAFT_FLUID_SIMULATOR_H
#define OPTICRAFT_FLUID_SIMULATOR_H

#include "utils/configs/Config_World.h"
#include "math/Hash_Utils.h"
#include "world/blocks/Block_Types.h"

#include <cstdint>
#include "world/fluids/Section_Fluid_Queue.h"
#include <glm/glm.hpp>

class Chunk_Manager;

class Fluid_Simulator {
public:
    // Клетка (и её соседи) изменилась: назначить отложенные тики тем из них, где есть жидкость.
    void notify_changed(Chunk_Manager& chunks, const glm::ivec3& position);
    // Поставить тик конкретной клетке (при загрузке чанка с текущей водой и т.п.).
    void schedule(const glm::ivec3& position, int delay_ticks);

    // Продвинуть симуляцию на delta_time секунд (звать каждый кадр из главного потока).
    void update(Chunk_Manager& chunks, float delta_time);
    void schedule_frost(glm::ivec3 position,int delay_ticks);

    void clear();
    // A removed section is no longer simulated; arrival reconstructs its
    // flowing/waterlogged/sponge/frost ticks from the saved blocks.
    void retire_section(int x,int y,int z)noexcept{
        m_queue.retire_section({x,y,z});m_frost_queue.retire_section({x,y,z});
    }
    size_t queue_bytes()const noexcept{return m_queue.payload_bytes()+m_frost_queue.payload_bytes();}
    size_t queue_sections()const noexcept{return m_queue.section_count()+m_frost_queue.section_count();}
    size_t frost_pending()const noexcept{return m_frost_queue.size();}
    size_t pending_count() const { return m_queue.size(); }
    uint64_t current_tick() const { return m_tick; }
    size_t queued_storage_count() const { return m_queue.size(); }

private:
    Section_Fluid_Queue m_queue;
    Section_Fluid_Queue m_frost_queue;
    uint64_t m_tick = 0;
    uint64_t m_sequence = 0;
    float m_accumulator = 0.0f;
};

#endif // OPTICRAFT_FLUID_SIMULATOR_H
