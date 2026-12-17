#pragma once
#include "core/app/Frame_Clock.h"

namespace OptiCraft::Vulkan {
class VulkanGameMirror;
class VulkanGameChunkFeed;
class PreparedChunkExchange;

// Вызывается только после возврата графического владельца. Отчёт не
// управляет кадрами и не обращается к симуляции.
void print_frame_window(VulkanGameMirror& mirror, const VulkanGameChunkFeed& feed,
                        const PreparedChunkExchange& prepared_exchange, const Frame_Clock::Stats& stats);
void write_frame_csv(VulkanGameMirror* mirror, bool world_loaded,
                     const PreparedChunkExchange& prepared_exchange, const Frame_Clock::Stats& stats);
}
