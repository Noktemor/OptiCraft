#pragma once
#include "rendering/vulkan/streaming/VulkanPreparedChunkFrame.h"
#include <chrono>
#include <glm/glm.hpp>

class Chunk_Manager;
struct Renderable_Chunk;

namespace OptiCraft::Vulkan {

// Захват резидентных чанков на владельце мира. Графика сообщает ёмкость
// и читает неизменяемый снимок, не получая доступа к Chunk_Manager.
class Vulkan_Chunk_Capture final {
public:
    using Clock=std::chrono::steady_clock;
    struct Request {
        int32_t dimension=0;
        uint64_t world_generation=0,chunk_epoch=0,tick=0,feed_revision=0;
        bool measure_payload=false;
    };

    void set_capacity(size_t capacity) noexcept { m_capacity.store(capacity,std::memory_order_release); }
    const PreparedChunkExchange& exchange() const noexcept { return m_exchange; }
    bool needs_refresh(uint64_t dirty,uint64_t interactive,Clock::time_point now=Clock::now()) const noexcept;
    void publish(const Chunk_Manager& world,std::span<const Renderable_Chunk> residents,
                 glm::vec3 eye,const Request& request);
    void reset(); // только после возврата владения миром

private:
    std::atomic<size_t> m_capacity{512};
    PreparedChunkExchange m_exchange;
    PreparedChunkCache m_cache;
    uint64_t m_selection_epoch=UINT64_MAX,m_selection_dirty=UINT64_MAX;
    uint64_t m_last_dirty=UINT64_MAX,m_last_interactive=UINT64_MAX;
    int32_t m_selection_dimension=INT32_MIN;
    size_t m_selection_capacity=0;
    std::vector<ChunkKey> m_selected_keys;
    std::array<int32_t,3> m_selection_center{};
    Clock::time_point m_last_selection_time{},m_last_capture_time{};
    bool m_pending=false;
};

} // namespace OptiCraft::Vulkan
