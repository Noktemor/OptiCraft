#pragma once
#include <cstdint>

namespace Chunk_MetaWord {
constexpr uint32_t index_mask=0x000fffffu;
constexpr uint32_t index(uint32_t word) noexcept {return word&index_mask;}
constexpr uint8_t value(uint32_t word) noexcept {return static_cast<uint8_t>(word>>24);}
constexpr uint32_t make(uint32_t i,uint8_t v) noexcept {return i|(uint32_t(v)<<24);}
} // namespace Chunk_MetaWord
