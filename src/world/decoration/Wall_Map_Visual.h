#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace Wall_Map_Visual {
// Presentation only. Slots are dense within a world, independent of saved IDs.
// Keep these texel counts and the item shader tag in sync with both shaders.
inline constexpr unsigned side=48, max_slots=256, gl_tiles_per_axis=16;
inline constexpr unsigned pixels_per_tile=side*side;
inline constexpr uint32_t paper=0xc5a16a;
inline constexpr unsigned item_tag=4096, light_values=256;
using Pixels=std::array<uint32_t,pixels_per_tile>;
inline constexpr size_t tile_bytes=sizeof(Pixels), buffer_bytes=max_slots*tile_bytes;
static_assert(gl_tiles_per_axis*gl_tiles_per_axis==max_slots);
struct Tile {
    uint8_t slot=0;
    Pixels pixels{};
};
using Tile_Ptr=std::shared_ptr<const Tile>;

// A render-buffer (or fence-completed Vulkan frame slot) retains the exact
// immutable payload last copied at each index. This prevents ABA/reused map
// IDs across worlds and uploads no pixels when the visible snapshot is stable.
class Upload_Slots {
public:
    template<class Upload>
    size_t refresh(std::span<const Tile_Ptr> visible,Upload&& upload) {
        size_t count=0;
        for(const auto& tile:visible){
            if(!tile||uploaded_[tile->slot]==tile)continue;
            upload(size_t(tile->slot)*tile_bytes,tile->pixels);
            uploaded_[tile->slot]=tile;
            ++count;
        }
        return count;
    }
    void clear() noexcept {uploaded_={};}
private:
    std::array<Tile_Ptr,max_slots> uploaded_{};
};
}
