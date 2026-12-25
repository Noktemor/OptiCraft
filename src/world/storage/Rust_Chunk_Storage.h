#pragma once
#include <cstddef>
#include <cstdint>

// Stable C ABI. Encoded views are owned by Rust thread-local scratch and valid
// until the next encoding call on the same thread. No foreign free, no retained
// pointers to C++ geometry, and no call per voxel.
extern "C" {
struct Oc_Chunk_Storage_Encoded {
    const uint8_t* data;
    size_t len;
    uint32_t status;
};
Oc_Chunk_Storage_Encoded oc_chunk_storage_encode_packed(
    uint32_t bits,const uint16_t* palette,size_t palette_len,
    const uint64_t* words,size_t words_len,size_t count) noexcept;
Oc_Chunk_Storage_Encoded oc_chunk_storage_encode_flat(const uint16_t* flat,size_t count) noexcept;
bool oc_chunk_storage_decode_blocks(const uint8_t* source,size_t bytes,uint8_t rle,uint8_t wide,
                                    uint16_t* destination,size_t count) noexcept;
bool oc_chunk_storage_crc32(const uint8_t* source,size_t bytes,uint32_t previous,uint32_t* result) noexcept;
struct Oc_Chunk_Storage_Meta_Layout {
    size_t blocks_len,meta_offset,end;
    uint32_t meta_count;
    uint8_t encoding,ordered;
};
bool oc_chunk_storage_parse_meta(const uint8_t* payload,size_t bytes,size_t voxel_count,
                                 uint8_t recovery,Oc_Chunk_Storage_Meta_Layout* result) noexcept;
// Flags: 1 = recovery suffix, 2 = local sky/lighting cache,
// 4 = resolved block light, 8 = resolved sky light.
Oc_Chunk_Storage_Encoded oc_chunk_storage_wrap_meta(uint8_t encoding,
    const uint8_t* blocks,size_t blocks_len,const uint32_t* entries,size_t entries_len,
    const uint8_t* sky,size_t sky_len,const uint8_t* block_light,size_t block_light_len,
    const uint8_t* final_sky,size_t final_sky_len,uint32_t flags) noexcept;
struct Oc_Chunk_Storage_Header {
    uint64_t index_offset,generation;
    uint32_t index_count,index_crc,version;
};
struct Oc_Chunk_Storage_Table_Range {
    uint64_t bytes;
    uint32_t first,count;
};
struct Oc_Chunk_Storage_Directory_Row {
    int32_t x,y,z;
    uint32_t first,count,crc;
};
bool oc_chunk_storage_parse_header(const uint8_t*,size_t,uint32_t slot,uint32_t sector,
    uint32_t side,uint32_t height,Oc_Chunk_Storage_Header*) noexcept;
bool oc_chunk_storage_write_header(const Oc_Chunk_Storage_Header*,uint32_t sector,
    uint32_t side,uint32_t height,uint8_t*,size_t) noexcept;
bool oc_chunk_storage_table_range(uint64_t offset,uint32_t count,uint32_t stride,
    uint32_t sector,uint64_t file_size,uint64_t max_bytes,Oc_Chunk_Storage_Table_Range*) noexcept;
bool oc_chunk_storage_parse_directory(const uint8_t*,size_t,Oc_Chunk_Storage_Directory_Row*,size_t) noexcept;
bool oc_chunk_storage_write_directory(const Oc_Chunk_Storage_Directory_Row*,size_t,uint8_t*,size_t) noexcept;
struct Oc_Chunk_Storage_Entry_Row {
    int32_t x,y,z;
    uint32_t first,sectors,payload,format,checksum,flags;
    uint64_t optical_low,optical_high,optical_tag;
};
bool oc_chunk_storage_parse_entries(const uint8_t*,size_t,uint32_t version,uint32_t sector,
    uint64_t file_size,const uint64_t* limits,const int32_t* group,Oc_Chunk_Storage_Entry_Row*,size_t) noexcept;
bool oc_chunk_storage_write_entries(const Oc_Chunk_Storage_Entry_Row*,size_t,uint8_t*,size_t) noexcept;
struct Oc_Chunk_Storage_Free_Built {
    size_t len;
    uint32_t next;
};
struct Oc_Chunk_Storage_Allocation {
    size_t len;
    uint32_t first,next,gap_first,gap_count;
};
// Range arrays use a checked C ABI layout: two adjacent uint32_t fields.
// Foreign arrays remain owned by C++; Rust mutates only the supplied span.
bool oc_chunk_storage_build_free(void* used,size_t count,void* free,size_t capacity,Oc_Chunk_Storage_Free_Built*) noexcept;
bool oc_chunk_storage_allocate(void* free,size_t count,uint32_t requested,uint32_t minimum,uint32_t next,Oc_Chunk_Storage_Allocation*) noexcept;
bool oc_chunk_storage_merge_free(void* free,size_t count,size_t* new_count) noexcept;
void* oc_chunk_storage_open_file(const uint8_t* path,size_t length) noexcept;
void oc_chunk_storage_close_file(void*) noexcept;
bool oc_chunk_storage_read_at(void*,uint64_t offset,uint8_t*,size_t) noexcept;
bool oc_chunk_storage_write_at(void*,uint64_t offset,const uint8_t*,size_t) noexcept;
bool oc_chunk_storage_sync_file(void*) noexcept;
bool oc_chunk_storage_create_file(const uint8_t* path,size_t length) noexcept;
bool oc_chunk_storage_sync_parent(const uint8_t* path,size_t length) noexcept;
}
