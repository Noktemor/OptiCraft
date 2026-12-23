//
// Created by noktemor on 11.02.2026.
//

#ifndef OPTICRAFT_CHUNK_H
#define OPTICRAFT_CHUNK_H

#include "world/chunks/Chunk_Height_Map.h"
#include "world/chunks/Orgasm_Resident_Memory.h"
#include "world/lighting/Chunk_Light_Grid.h"
#include "world/lighting/Initial_Sky_Cache.h"
#include "world/lighting/Resolved_Light_Proof.h"
#include "world/lighting/Resolved_Sky_Proof.h"
#include "utils/configs/Config_Render.h"
#include "utils/configs/Config_World.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstring>
#include <vector>
#include <utility>
#include <span>
#include "world/dimensions/Dimension.h"
#include <functional>
#include <optional>
#include <memory>
#include <unordered_map>
#include <glm/glm.hpp>
#include "world/blocks/Block_Types.h"
#include "world/chunks/Chunk_MetaWord.h"
#include "world/generation/Generation_Light_Propagation.h"
#include "world/generation/Gpu_Overlay_Reference.h"
struct Chunk_Vertex {
    float x, y, z;
    float u, v;
    float nx, ny, nz;
    float light;
};

// Вершина непрозрачной геометрии чанка (жадный меш). Один квад может покрывать целый
// прямоугольник одинаковых граней (например 12x5 блоков камня), поэтому UV здесь — не готовые
// текстурные координаты, а ЛОКАЛЬНЫЕ координаты в блоках (0..w, 0..h), а прямоугольник спрайта
// в атласе передаётся отдельно (rect = u_min, v_min, u_max, v_max). Фрагментный шейдер делает
// uv = mix(rect.xy, rect.zw, fract(local)) — текстура блока повторяется внутри слитого квада.
// Нормаль сведена к ny: шейдер смотрит только на её Y (верх / низ / бок).

// Граничные позиции секции: клетки на шести её гранях. Порядок: +X и -X — (z, y) по 32x8; +Y и -Y —
// (z, x) по 32x32; +Z и -Z — (x, y) по 32x8. Всего 3072. Переход между секциями идёт только через
// совпадающие позиции общей грани (одна и та же (u, v) у обеих секций), см. Section_Connectivity.
namespace Section_Boundary {
    inline constexpr int kCount = 2 * 256 + 2 * 1024 + 2 * 256;
    // Первая позиция каждой грани (порядок граней: 0 +X, 1 -X, 2 +Y, 3 -Y, 4 +Z, 5 -Z).
    inline constexpr int kBase[6] = {0, 256, 512, 1536, 2560, 2816};
    // Слов в маске позиций грани (бит — локальная позиция p - kBase[грань]): 256 или 1024 бита.
    inline constexpr int kFaceWords[6] = {4, 4, 16, 16, 4, 4};
    inline constexpr uint8_t kNoComp = 0xFF;  // позиция непрозрачна
    inline constexpr int kMaxComps = 255;     // номера компонент 0..254, 0xFF занят под kNoComp
    inline int face_of(int p) {
        if (p < 256) return 0;
        if (p < 512) return 1;
        if (p < 1536) return 2;
        if (p < 2560) return 3;
        if (p < 2816) return 4;
        return 5;
    }
}

// Связность граничных клеток секции (см. get_renderable_chunks). Видимость через секцию — это переход
// от одной граничной клетки к совпадающей клетке соседней секции, поэтому грань целиком не годится:
// в пористых пещерах к одной грани прилегает много несвязанных полостей, и грубая модель склеивает их.
//   Open   — все граничные позиции проходимы и связаны между собой; значение по умолчанию (секция, для
//            которой связность ещё не посчитана, не отсекает то, что за ней), и для воздуха целиком.
//   Closed — проходимых граничных позиций нет: через секцию не пройти, видны только её собственные грани.
//   Mixed  — компоненты, касающиеся граничных позиций. Для каждой грани — записи Face_Comp (номер компоненты и
//            смещение её маски в masks): бит маски — локальная позиция грани. Позиции двух соседних граней
//            совпадают по локальному индексу (см. kBase), поэтому переход между секциями — пересечение масок.
//            Внутренние полости без выхода на границу сюда не попадают: через них обзор наружу не идёт.
struct Section_Connectivity {
    enum class Kind : uint8_t { Open, Closed, Mixed };
    struct Face_Comp {
        uint8_t comp;
        uint32_t mask;
        bool operator==(const Face_Comp&) const = default;
    };
    Kind kind = Kind::Open;
    uint16_t comp_count = 0;
    // Записи граней: face_comps[face_begin[f] .. face_begin[f + 1]), по возрастанию номера компоненты.
    std::array<uint16_t, 7> face_begin{};
    std::vector<Face_Comp> face_comps;
    std::vector<uint64_t> masks;
};

// Что нужно знать CPU о секции чанка (8 слоёв по Y). Сама геометрия живёт на видеокарте и
// строится компьют-шейдерами; здесь — только маска видов для отрисовки, границы для отсечения и связность.
struct Chunk_Section_Range {
    // Какие виды геометрии возможны в секции: 1 — непрозрачные кубы, 2 — блоки формы, 4 — флора, 8 — жидкость.
    uint8_t kinds = 0;
    float min_y = 0.0f;
    float max_y = 0.0f;
    bool has_geometry = false;
    // Связность для отсечения укрытий. Считается и для секций без геометрии: воздух тоже проводит обзор.
    Section_Connectivity conn;
};

// Счётчик изменений связности секций: растёт, когда у какого-либо чанка меняется Section_Connectivity. Смена
// мешей без изменения связности его не трогает. По нему кэш обхода достижимости (get_renderable_chunks)
// решает, нужен ли пересчёт.
uint64_t current_connectivity_epoch();

// Каналов полезной нагрузки GPU-мешера: 0 блоки, 1 метаданные, 2 свет своего чанка;
// 3..8 блоки граней соседей (-X,+X,-Y,+Y,-Z,+Z); 9..14 свет граней соседей; 15 — кольцо блоков
// рёбер и углов (AO у границ чанка, высоты жидкости); 16..21 метаданные граней соседей (уровень
// жидкости); 22 — метаданные кольца. См. mesh_greedy.comp и mesh_misc.comp.
// Канал 23 — coarse-сетка блоков для solid LOD; канал 24 — соответствующие метаданные,
// чтобы сохранять ориентацию и активное состояние блоков. Канал 0 остаётся полноразмерным
// для блоков сложной формы, флоры и жидкостей.
inline constexpr int kGpuMeshChannelCount = 25;
// Заголовок чанка в батче GPU: слот, (флаги, маска видов) + по одному uvec4 на канал.
inline constexpr int kGpuHeaderStride = 2 + kGpuMeshChannelCount;

// Кольцо для AO: клетки за границей чанка, у которых две или три координаты вне 0..size-1.
// Грани за одной границей берутся из шести снимков граней, а рёбра и углы (соседние по диагонали
// чанки) — отсюда. Порядок: 4 ребра вдоль Y (x и z вне), 4 вдоль X (y и z), 4 вдоль Z (x и y), 8 углов.
namespace Chunk_Ring {
    inline constexpr int kEdgeXBase = 4 * Config::chunk_height;
    inline constexpr int kEdgeZBase = kEdgeXBase + 4 * Config::chunk_size;
    inline constexpr int kCornerBase = kEdgeZBase + 4 * Config::chunk_size;
    inline constexpr int kSize = kCornerBase + 8;
}

// Индекс клетки кольца по координатам -1..size (ровно две или три координаты вне диапазона);
// -1 для всех остальных клеток. Должен совпадать с ring_index в mesh_greedy.comp.
inline int chunk_ring_index(int x, int y, int z) {
    constexpr int N = Config::chunk_size;
    constexpr int H = Config::chunk_height;
    const bool ox = x < 0 || x >= N;
    const bool oy = y < 0 || y >= H;
    const bool oz = z < 0 || z >= N;
    const int out = int(ox) + int(oy) + int(oz);
    if (out < 2) return -1;
    const int px = x >= N ? 1 : 0;  // 0 — сторона отрицательная, 1 — положительная
    const int py = y >= H ? 1 : 0;
    const int pz = z >= N ? 1 : 0;
    if (out == 3) return Chunk_Ring::kCornerBase + px + 2 * py + 4 * pz;
    if (!oy) return (px + 2 * pz) * H + y;
    if (!ox) return Chunk_Ring::kEdgeXBase + (py + 2 * pz) * N + x;
    return Chunk_Ring::kEdgeZBase + (px + 2 * py) * N + z;
}

// Обратное к chunk_ring_index: координаты клетки кольца относительно угла чанка.
inline void chunk_ring_coords(int index, int& x, int& y, int& z) {
    constexpr int N = Config::chunk_size;
    constexpr int H = Config::chunk_height;
    if (index < Chunk_Ring::kEdgeXBase) {
        const int e = index / H;
        x = (e & 1) ? N : -1;
        z = (e & 2) ? N : -1;
        y = index - e * H;
    } else if (index < Chunk_Ring::kEdgeZBase) {
        const int j = index - Chunk_Ring::kEdgeXBase;
        const int e = j / N;
        y = (e & 1) ? H : -1;
        z = (e & 2) ? N : -1;
        x = j - e * N;
    } else if (index < Chunk_Ring::kCornerBase) {
        const int j = index - Chunk_Ring::kEdgeZBase;
        const int e = j / N;
        x = (e & 1) ? N : -1;
        y = (e & 2) ? H : -1;
        z = j - e * N;
    } else {
        const int c = index - Chunk_Ring::kCornerBase;
        x = (c & 1) ? N : -1;
        y = (c & 2) ? H : -1;
        z = (c & 4) ? N : -1;
    }
}

// Всё, что CPU хранит о меше чанка. Вершин и квадов здесь нет: их строит видеокарта (см. Renderer).
struct Chunk_Meshes {
    std::array<Chunk_Section_Range, Config::chunk_section_count> sections;
    // Bit per vertical section. On a partial edit, compute meshing and GPU range replacement
    // touch only these sections; all other section streams remain resident and unchanged.
    uint8_t section_update_mask = static_cast<uint8_t>((1u << Config::chunk_section_count) - 1u);
    // Объединение видов геометрии всех секций (0 — рисовать нечего).
    uint8_t gpu_kinds = 0;
    // 1 = full detail, 2 = medium LOD, 4 = distant LOD.
    uint8_t lod_stride = 1;
    // Снимок области захвата (изометрия): отрицательные грани не строятся — рисуются только +X/+Y/+Z.
    bool positive_faces_only = false;
    // Версия геометрии: глобально уникальный номер снимка блоков, по которому построены квады на видеокарте
    // (Chunk::allocate_geometry_version). 0 — геометрии нет.
    uint64_t geometry_version = 0;
    // true — задача пересобрала только свет: блоки совпадают с geometry_version, квады на видеокарте не
    // пересоздаются, обновляется лишь световой объём ручки (см. Renderer::submit_gpu_batch).
    bool light_only = false;
    // Изменение сделано игроком: загрузить геометрию в GPU в приоритетном порядке
    // и не запускать на ней анимацию появления чанка.
    bool urgent_update = false;
    // Полезная нагрузка для видеокарты (палитры и битово упакованные значения каналов).
    // После публикации неизменяема: GPU может повторно запросить нагрузку при
    // расширении диапазонов, а старый кадр удерживает собственную версию.
    bool gpu_upload_pending = false;
    std::vector<uint32_t> gpu_words;
    // На канал: смещение палитры, смещение упакованных слов, битность (0 = одно значение).
    // Смещения относительно начала этой нагрузки; Renderer переносит их при загрузке (submit_gpu_batch).
    std::array<std::array<uint32_t, 3>, kGpuMeshChannelCount> gpu_channels{};
};

class Chunk_Manager;
class World_Generator;
class Texture_Atlas;

// Блоки чанка хранятся палитрой, как в Minecraft: у чанка есть небольшой список ТОЛЬКО тех
// блоков, которые в нём реально встречаются (палитра), а каждый воксель хранит не id блока, а
// номер в этом списке, упакованный в 1/2/4/8 бит:
//
//   блоков в чанке   бит на воксель   размер данных (32x32x32)
//   1 (воздух/камень)       0                 0 байт (данных нет вообще)
//   2                       1                 4 КБ
//   3..4                    2                 8 КБ
//   5..16                   4                16 КБ
//   17..256                 8                32 КБ   (как было раньше у ВСЕХ чанков)
//   257..65536              16               64 КБ   (палитра переполнилась — ширина растёт сама)
//
// Ширины подобраны степенями двойки, чтобы чтение воксела сводилось к сдвигам и маскам без
// деления — get() вызывается в самых горячих циклах (мешинг, освещение).
// Палитра хранит полноценные Block_ID (uint16): ограничения на число видов блоков нет,
// кроме самого пространства id (k_max_block_types).
class Chunk_Block_Grid {
public:
    static constexpr size_t voxel_count = static_cast<size_t>(Config::chunk_size) *
                                           Config::chunk_height * Config::chunk_size;

private:
    std::vector<Block_ID> m_palette;  // номер в палитре -> id блока (всегда минимум 1 запись)
    std::vector<uint16_t> m_counts;   // сколько вокселей использует каждая запись палитры
    std::vector<uint64_t> m_words;    // dense words, or dictionary followed by packed word indices
    std::shared_ptr<const std::vector<uint64_t>> m_shared_words;
    uint16_t m_word_dict=0;           // number of dictionary entries; zero means dense
    uint8_t m_word_dict_bits=0;
    bool m_sparse_word_dict=false;
    uint8_t m_bits = 0;               // 0, 1, 2, 4, 8 или 16
    uint8_t m_log_bits = 0;           // log2(m_bits)
    uint8_t m_word_shift = 0;         // log2(вокселей в 64-битном слове)
    uint8_t m_slot_mask = 0;          // (вокселей в слове) - 1
    uint32_t m_value_mask = 0;        // (1 << m_bits) - 1

    // Метаданные блока (см. Block_Meta в Block_Types.h): ориентация бревна, сторона, куда
    // смотрит печь, флаг "активен". Хранятся РЕДКО — почти все блоки мира имеют meta = 0.
    // Раньше это была разреженная карта (unordered_map): она дублировалась в каждый снимок
    // мешинга (6-7 раз на чанк за кадр) и в задачи — и стала скрытым тормозом горячего пути.
    // Одно слово на запись: младшие биты — индекс, верхний байт — значение.
    // Порядок индексов сохраняется; дисковый и GPU форматы кодируются отдельно.
    static_assert(voxel_count-1<=Chunk_MetaWord::index_mask);
    std::vector<uint32_t> m_meta;
    // Optional immutable disk/IO seed only. Consumed before resident publication.
    Initial_Sky_Cache::Snapshot m_initial_sky_cache;

    size_t lower_meta_slot(uint32_t i) const noexcept {
        if(m_meta.size()<=8){
            size_t j=0;
            while(j<m_meta.size()&&Chunk_MetaWord::index(m_meta[j])<i)++j;
            return j;
        }
        size_t low=0,high=m_meta.size();
        while(low<high){
            const size_t mid=low+(high-low)/2;
            if(Chunk_MetaWord::index(m_meta[mid])<i)low=mid+1;
            else high=mid;
        }
        return low;
    }
    bool matches_meta_slot(size_t j,uint32_t i) const noexcept {
        return j<m_meta.size()&&Chunk_MetaWord::index(m_meta[j])==i;
    }
    void insert_meta_slot(size_t j,uint32_t i,uint8_t value) {
        reserve_meta_slot();
        m_meta.insert(m_meta.begin()+j,Chunk_MetaWord::make(i,value));
    }

    static constexpr size_t index(int x, int y, int z) {
        return (static_cast<size_t>(y) * Config::chunk_size + static_cast<size_t>(z)) *
               Config::chunk_size + static_cast<size_t>(x);
    }

    static constexpr uint8_t bits_for_palette(size_t palette_size) {
        return palette_size <= 1 ? 0 : palette_size <= 2 ? 1 : palette_size <= 4 ? 2
             : palette_size <= 16 ? 4 : palette_size <= 256 ? 8 : 16;
    }
    static constexpr size_t capacity_for_bits(uint8_t bits) {
        return bits == 0 ? 1 : (static_cast<size_t>(1) << bits);
    }

    void apply_bits(uint8_t bits);
    uint64_t word_at(size_t i) const noexcept {
        if(!m_word_dict)return m_words[i];
        const auto& encoded=m_shared_words?*m_shared_words:m_words;
        size_t start=m_word_dict;
        if(m_sparse_word_dict){
            const size_t group=i>>6,offset=i&63;
            const uint64_t mask=encoded[start+group*2];
            const uint64_t info=encoded[start+group*2+1];
            const uint64_t bit=uint64_t{1}<<offset;
            if(!(mask&bit))return encoded[info>>32];
            i=uint32_t(info)+std::popcount(mask&(bit-1));
            const size_t logical_words=voxel_count/(64u/m_bits);
            start+=2*((logical_words+63)/64);
        }
        const size_t pos=i*m_word_dict_bits;
        const auto code=encoded[start+(pos>>6)]>>(pos&63u);
        return encoded[code&((uint32_t{1}<<m_word_dict_bits)-1u)];
    }
    void ensure_dense_words();
    // Перепаковывает номера под новую ширину (remap — необязательная таблица старый -> новый номер).
    void repack(uint8_t new_bits, const uint16_t* remap = nullptr);

    uint16_t index_at(size_t i) const {
        if (m_bits == 0) return 0;
        const uint64_t word = word_at(i >> m_word_shift);
        const unsigned offset = (static_cast<unsigned>(i) & m_slot_mask) << m_log_bits;
        return static_cast<uint16_t>((word >> offset) & m_value_mask);
    }
    void write_index(size_t i, uint16_t palette_index) {
        uint64_t& word = m_words[i >> m_word_shift];
        const unsigned offset = (static_cast<unsigned>(i) & m_slot_mask) << m_log_bits;
        word = (word & ~(static_cast<uint64_t>(m_value_mask) << offset)) |
               (static_cast<uint64_t>(palette_index) << offset);
    }
    // Номер записи палитры для id блока; добавляет запись (при необходимости расширяя битность).
    uint16_t palette_index_for(Block_ID block_id, bool reuse_empty = true);

public:
    Chunk_Block_Grid() { m_palette.assign(1, 0); m_counts.assign(1, static_cast<uint16_t>(voxel_count)); }

    Block_Types get(int x, int y, int z) const {
        return static_cast<Block_Types>(m_palette[index_at(index(x, y, z))]);
    }

    // Conservative exact fast path for cache reuse. Different palette layouts
    // may still represent identical blocks; callers then compare decoded rows.
    bool same_palette_field(const Chunk_Block_Grid& other) const noexcept {
        if(m_bits!=other.m_bits||m_palette!=other.m_palette)return false;
        if(!m_bits)return true;
        if(!m_word_dict&&!other.m_word_dict)return m_words==other.m_words;
        const size_t words=voxel_count/(64u/m_bits);
        for(size_t i=0;i<words;++i)if(word_at(i)!=other.word_at(i))return false;
        return true;
    }

    // Decode just one contiguous X row. Compressed palette words are resolved
    // once per word, rather than once per queried voxel.
    void unpack_row(int y,int z,Block_ID* out) const noexcept {
        constexpr size_t n=Config::chunk_size;
        if(!m_bits){std::fill_n(out,n,m_palette[0]);return;}
        const size_t start=index(0,y,z),end=start+n;
        const size_t per_word=size_t{1}<<m_word_shift;
        for(size_t i=start;i<end;){
            const size_t offset=i&(per_word-1);
            uint64_t word=word_at(i>>m_word_shift)>>(offset*m_bits);
            const size_t limit=std::min(end-i,per_word-offset);
            for(size_t k=0;k<limit;++k,word>>=m_bits)out[i-start+k]=m_palette[word&m_value_mask];
            i+=limit;
        }
    }

    // Замена блока сбрасывает его метаданные: новый блок не должен унаследовать
    // ориентацию/активность от прежнего.
    void set(int x, int y, int z, Block_Types type) {
        const size_t i = index(x, y, z);
        const Block_ID id = static_cast<Block_ID>(type);
        const uint16_t old_index = index_at(i);
        if (m_palette[old_index] == id) return;
        ensure_dense_words(); // failing conversion leaves the old field intact
        const uint16_t new_index = palette_index_for(id); // all potentially throwing work first
        if(!m_meta.empty()){
            const auto key=static_cast<uint32_t>(i);
            const auto j=lower_meta_slot(key);
            if(matches_meta_slot(j,key))m_meta[j]=Chunk_MetaWord::make(key,0);
        }
        // old_index не меняется при перепаковке "на месте" (записи не переупорядочиваются)
        m_initial_sky_cache.reset();
        --m_counts[old_index];
        ++m_counts[new_index];
        write_index(i, new_index);
    }

    void fill(Block_Types type) {
        m_initial_sky_cache.reset();
        m_palette.assign(1, static_cast<Block_ID>(type));
        m_counts.assign(1, static_cast<uint16_t>(voxel_count));
        // Оставляем буфер упакованных слов у чанка: при повторном использовании
        // слота/чанка это исключает лишнюю пару free/alloc.
        if(m_word_dict)std::vector<uint64_t>().swap(m_words);
        else m_words.clear();
        m_shared_words.reset();
        m_word_dict=0;
        apply_bits(0);
        m_meta.clear();
    }

    // Загрузка/сохранение целиком "плоским" массивом id (voxel_count байт, порядок y,z,x).
    // Строит палитру за один проход — намного быстрее, чем voxel_count вызовов set().
    void assign_flat(const Block_ID* flat);
    void unpack(Block_ID* out) const;
    // Direct projection of palette indices to a caller-supplied byte table.
    // Does not expose internal encoded words or change any grid state.
    bool unpack_palette_bytes(std::span<const uint8_t> map,std::span<uint8_t> out) const noexcept;
    // Top-down scan of packed palette words; one bit per still-unresolved
    // column. Map bit 1 identifies sky-opaque IDs.
    bool project_opaque_tops(std::span<const uint8_t> map,std::span<int8_t> tops,
        const std::array<uint16_t,Config::chunk_height>& counts)const noexcept;
    // Плоская копия метаданных (voxel_count байт): все 0, кроме записей в m_meta.
    // Мешинг на GPU берёт весь чанк за одно memcpy вместо распаковки карты.
    void unpack_meta(uint8_t* out) const;
    // Выкидывает записи палитры, которые больше никто не использует, и ужимает битность.
    // Зовётся после генерации и перед сохранением: set() только добавляет записи.
    void compact();

    uint8_t get_meta(int x, int y, int z) const {
        if(m_meta.empty())return 0;
        const auto i=static_cast<uint32_t>(index(x,y,z));
        if(m_meta.size()<=8){
            for(const auto word:m_meta)
                if(Chunk_MetaWord::index(word)==i)return Chunk_MetaWord::value(word);
            return 0;
        }
        const auto j=lower_meta_slot(i);
        return matches_meta_slot(j,i)?Chunk_MetaWord::value(m_meta[j]):0;
    }

    // Reserve an entire metadata pair before changing the block or either entry.
    // One target ID per chunk: reserve enough metadata entries for both cells.
    // Only unused palette entries/capacity may change during preparation.
    void prepare_pair_write(Block_Types type, size_t meta_pairs, bool reuse_empty = true) {
        ensure_dense_words();
        if(meta_pairs)m_meta.reserve(m_meta.size()+meta_pairs);
        (void)palette_index_for(static_cast<Block_ID>(type), reuse_empty);
    }
    void reserve_meta_slot() {
        if(m_meta.size()==m_meta.capacity())
            m_meta.reserve(std::max(m_meta.size()+1,m_meta.capacity()*2));
    }
    void prepare_meta_write(int x, int y, int z, uint8_t value) {
        if (value == 0) return;
        const auto i = static_cast<uint32_t>(index(x,y,z));
        if(!matches_meta_slot(lower_meta_slot(i),i))reserve_meta_slot();
    }

    void set_meta(int x, int y, int z, uint8_t value) {
        const auto i=static_cast<uint32_t>(index(x,y,z));
        const auto j=lower_meta_slot(i);
        if(matches_meta_slot(j,i))m_meta[j]=Chunk_MetaWord::make(i,value);
        else if(value!=0)insert_meta_slot(j,i,value);
    }

    const std::vector<uint32_t>& packed_meta_entries() const { return m_meta; }

    // Блоки, записанные в палитре (могут включать уже не используемые записи).
    const std::vector<Block_ID>& palette() const { return m_palette; }
    template<class Predicate> bool any_used_block(Predicate&& predicate) const {
        for(size_t i=0;i<m_palette.size();++i)if(m_counts[i]&&predicate(m_palette[i]))return true;
        return false;
    }
    const Initial_Sky_Cache::Snapshot& initial_sky_cache() const noexcept {return m_initial_sky_cache;}
    void set_initial_sky_cache(Initial_Sky_Cache::Snapshot cache) noexcept {m_initial_sky_cache=std::move(cache);}
    Initial_Sky_Cache::Snapshot take_initial_sky_cache() noexcept {return std::exchange(m_initial_sky_cache,{}); }
    // Read-only view for value snapshots; callers copy before leaving the owner.
    void copy_palette_words(std::vector<uint64_t>& out) const;
    // Only sealed generation/load results use this format. The first edit
    // expands privately, before modifying the voxel or its metadata.
    void compress_readmostly();
    uint8_t palette_index_bits() const noexcept { return m_bits; }
    bool has_meta() const { return !m_meta.empty(); }
    void clear_meta() { m_meta.clear(); }
    // Генерация и нормализованная загрузка идут по порядку без поиска.
    void set_meta_by_index(uint32_t linear_index, uint8_t value) {
        if(linear_index>=voxel_count||value==0)return;
        if(m_meta.empty()||Chunk_MetaWord::index(m_meta.back())<linear_index){
            reserve_meta_slot();
            m_meta.push_back(Chunk_MetaWord::make(linear_index,value));
        }else{
            const auto j=lower_meta_slot(linear_index);
            if(matches_meta_slot(j,linear_index))m_meta[j]=Chunk_MetaWord::make(linear_index,value);
            else insert_meta_slot(j,linear_index,value);
        }
    }

    // Весь чанк состоит из одного блока (после compact()): воздух над землёй, сплошной камень.
    bool is_uniform() const { return m_palette.size() == 1 || m_bits == 0; }
    Block_Types uniform_block() const { return static_cast<Block_Types>(m_palette[0]); }
    // Сколько записей в палитре и сколько байт реально занимают данные чанка (для отладки/F3).
    size_t palette_size() const { return m_palette.size(); }
    size_t memory_bytes() const {
        return (m_shared_words?m_shared_words->size():m_words.size()) * sizeof(uint64_t) + m_palette.size() * sizeof(Block_ID) +
               m_counts.size() * sizeof(uint16_t) +
               m_meta.size() * sizeof(uint32_t);
    }
    size_t owned_capacity_bytes() const noexcept {
        return m_palette.capacity()*sizeof(Block_ID)+m_counts.capacity()*sizeof(uint16_t)+
            m_words.capacity()*sizeof(uint64_t)+m_meta.capacity()*sizeof(uint32_t);
    }
    Chunk_Residency::SharedHeap shared_word_capacity()const noexcept{
        return {m_shared_words.get(),m_shared_words?sizeof(*m_shared_words)+m_shared_words->capacity()*sizeof(uint64_t):0,
            Chunk_Residency::HeapKind::Blocks};
    }
    Chunk_Residency::SharedHeap initial_sky_capacity()const noexcept{
        return {m_initial_sky_cache.get(),m_initial_sky_cache?sizeof(*m_initial_sky_cache)+m_initial_sky_cache->capacity():0,
            Chunk_Residency::HeapKind::Proof};
    }
    // Optional diagnostic: consumers can count shared payload only once.
    const std::vector<uint64_t>* shared_word_payload() const noexcept {return m_shared_words.get();}
    constexpr size_t size_bytes() const { return voxel_count * sizeof(Block_ID); }  // размер распакованного вида
};

using Chunk_Neighbor_Lookup = std::function<Block_Types(int world_x, int world_y, int world_z)>;

// Mesh jobs only need one-cell borders from neighboring chunks. Copying six complete
// 48 KiB chunks was needlessly expensive (336 KiB/job). A face snapshot is only 32*32
// bytes for blocks or 32*32 bytes for light (one packed block+sky byte per voxel,
// same convention as Chunk_Light_Grid).
struct Chunk_Block_Face {
    std::array<Block_ID, static_cast<size_t>(Config::chunk_size) * Config::chunk_height> data{};
    // Метаданные блоков той же грани: нужны мешеру, чтобы знать уровень жидкости у соседа.
    std::array<uint8_t, static_cast<size_t>(Config::chunk_size) * Config::chunk_height> meta{};

    Block_Types get(int a, int b) const {
        return static_cast<Block_Types>(data[static_cast<size_t>(b) * Config::chunk_size + a]);
    }
    uint8_t get_meta(int a, int b) const {
        return meta[static_cast<size_t>(b) * Config::chunk_size + a];
    }
};

struct Chunk_Light_Face {
    static constexpr size_t voxel_count = static_cast<size_t>(Config::chunk_size) * Config::chunk_height;
    std::array<uint8_t, voxel_count> data{};

    uint8_t get(int a, int b) const {
        return data[static_cast<size_t>(b) * Config::chunk_size + a];
    }
};

using Chunk_Block_Faces = std::array<std::optional<Chunk_Block_Face>, 6>;
using Chunk_Light_Faces = std::array<std::optional<Chunk_Light_Face>, 6>;
using Chunk_Light_Lookup = std::function<uint8_t(int world_x, int world_y, int world_z)>;
// Метаданные блока за границей чанка (уровень жидкости соседа). nullptr/пусто = 0.
using Chunk_Meta_Lookup = std::function<uint8_t(int world_x, int world_y, int world_z)>;

// Готовит данные чанка для GPU-мешеров: связность секций, маски видов геометрии и упакованную
// нагрузку (блоки, метаданные, свет, грани соседей и кольцо). Грани соседей, которых нет в снимке,
// достраиваются лукапами, и только там, где на собственной границе есть блок, которому нужны соседи.
Chunk_Meshes prepare_chunk_gpu_input(const Chunk_Block_Grid& blocks,
                                  const Chunk_Light_Grid& light,
                                  const Chunk_Block_Faces& neighbor_blocks,
                                  const Chunk_Light_Faces& neighbor_light,
                                  int chunk_x, int chunk_y, int chunk_z,
                                  const Chunk_Neighbor_Lookup& neighbor_lookup,
                                  const Chunk_Light_Lookup& light_lookup,
                                  const Chunk_Meta_Lookup& meta_lookup,
                                  bool only_positive_faces,
                                  int lod_stride = 1);

// Таблицы правил мешеров для GPU.
struct Gpu_Mesh_Tables {
    // Бит 0: жадно-мешаемый блок; 1: прозрачный; 2: uses_meta; 3: cull_same; 4: непрозрачный куб
    // (закрывает AO соседних углов); 5: флора; 6: жидкость; 7: блок формы; 8: закрывает грань блока
    // формы; 9: состояние «жидкость»; биты 10..12: форма (Block_Shape).
    std::vector<uint32_t> flags;   // по id до Block_Registry::id_capacity()
    // Упакованный свет (sky<<4 | block) -> огрублённый (сейчас тождественный).
    std::array<uint32_t, 256> light_coarse{};
    // Боксы блоков формы в 1/64 клетки: shape_index[(форма * 256 + метаданные) * 2] — число боксов,
    // следующий элемент — смещение (в парах) в shape_boxes; бокс = пара слов (см. mesh_misc.comp).
    std::vector<uint32_t> shape_index;
    std::vector<uint32_t> shape_boxes;
};
Gpu_Mesh_Tables gpu_mesh_tables();

// Полный непрозрачный куб (Mesh_Tables::occludes): клетка с таким блоком закрывает обзор. Тем же правилом строится
// связность секций (Section_Connectivity) и проверяется, не стоит ли глаз камеры внутри такого блока.
bool block_occludes_view(Block_Types type);

struct Light_Saved_Roofs;
class Chunk {
    friend class Chunk_Manager; // transfer private, unpublished promotion data into a pool slot
private:
    int m_chunk_x;
    int m_chunk_y;
    int m_chunk_z;

    Chunk_Block_Grid m_blocks;
    Chunk_Light_Grid m_block_light; // packed: low nibble block light, high nibble sky light
    // One-shot trace metadata, never a light validity certificate.
    uint8_t m_disk_trace_channels=0;
    bool m_worker_local_light_ready=false; // one-shot arrival proof
    std::optional<Resolved_Light_Proof::Digest> m_optical_digest;
    std::unique_ptr<Resolved_Light_Proof::Candidate> m_resolved_light_candidate;
    std::unique_ptr<Resolved_Sky_Proof::Candidate> m_resolved_sky_candidate;
    std::shared_ptr<const Light_Saved_Roofs> m_worker_roofs;
    // Compact proof for subsequent direct-sun passes.
    std::optional<Resolved_Sky_Proof::Live_Proof> m_resolved_sky_direct_proof;
    static_assert(Config::chunk_size*Config::chunk_size<=UINT16_MAX);
    std::array<uint16_t, Config::chunk_height> m_layer_block_count{};
    // Локальная карта высот: индекс z*chunk_size+x хранит максимальный Y непрозрачного
    // для солнечного света блока внутри чанка; -1 означает, что в колонке таких блоков нет.
    // Она строится при генерации/загрузке и обновляется O(1) при обычной правке блока.
    static_assert(Config::chunk_size == 32 && Config::chunk_height == 32);
    Chunk_Height_Map m_column_top_opaque;

    const World_Generator* m_world_generator = nullptr;
    Dimension_Id m_dimension = Dimension_Id::Overworld;
    const Chunk_Manager* m_chunk_manager = nullptr;
    const Texture_Atlas* m_texture_atlas = nullptr;

    std::shared_ptr<const Chunk_Meshes> m_meshes;
    bool m_is_mesh_dirty = true;
    // Геометрия (блоки, метаданные, первый меш) требует полной пересборки. Если сброшен, а m_is_mesh_dirty
    // поднят, пересобрать достаточно световой объём (см. mark_light_dirty).
    bool m_geometry_dirty = true;
    static inline std::atomic<uint64_t> s_dirty_events{0};
    // Растёт при каждой пометке грязности (см. mark_mesh_dirty): задача пересборки запоминает его
    // на моменте снимка, и если к её применению он вырос, правка легла уже после снимка.
    uint64_t m_dirty_epoch = 0;
    static inline std::atomic<uint64_t> s_interactive_events{0};
    uint64_t m_interactive_mesh_epoch = 0;
    uint8_t m_dirty_section_mask = static_cast<uint8_t>((1u << Config::chunk_section_count) - 1u);
    uint64_t m_mesh_seq_issued = 0;
    // Уникальный номер ОБЪЕКТА (выдаётся в конструкторе из глобального счётчика, с 1). Позиция
    // для этого не годится: выгрузили и загрузили заново — позиция та же, объект уже другой.
    uint64_t m_instance_id = 0;
    // Отличает чанк, который игрок действительно правил, от нетронутого.
    // Нетронутый чанк полностью восстанавливается генератором по сиду, поэтому
    // писать его на диск бессмысленно: раньше выгрузка сохраняла ВСЕ чанки
    // подряд, то есть тысячи записей по 32 КБ при обычной ходьбе по миру.
    // Истина, если блоки или их метаданные менялись после последней загрузки/генерации.
    // Chunk_Manager использует флаг, чтобы сохранять изменённые чанки и не писать нетронутые.
    bool m_is_modified = false; // authored world data, not disposable GPU-generated terrain
    bool m_work_snapshot_needed = false; // dirtiness relative to the durable working tree
    uint64_t m_work_snapshot_epoch = 0; // advances even on metadata/direct authored edits
    // Changes even for fully occluded replacements that skip geometry rebuild.
    uint64_t m_blocks_version = 1;
    OptiCraft::Vulkan::OverlayReference m_overlay_reference;
    uint64_t m_overlay_reference_version=0;
    uint64_t m_mesh_version = 0;
    // Кольцо относительно игрока (max по |dx|,|dz|,|dy|, 255 = неизвестно) и поколение вида, в котором оно
    // посчитано. Менеджер пересчитывает кольца при каждой смене чанка игрока.
    uint8_t m_view_ring = 255;
    uint32_t m_view_generation = 0;

public:
    Chunk(int chunk_x, int chunk_y, int chunk_z, const World_Generator& generator);
    // Измерение, которому принадлежит чанк: задаётся генератором при создании и определяет
    // ключ хранения (region-файлы разных измерений не смешиваются).
    Dimension_Id get_dimension_id() const { return m_dimension; }

    void set_chunk_manager(const Chunk_Manager* manager) { m_chunk_manager = manager; }
    void set_texture_atlas(const Texture_Atlas* atlas) { m_texture_atlas = atlas; }

    void generate_blocks();
    // Завершает пакетную генерацию: размещает декорации, уплотняет палитру и обновляет metadata.
    // already_known_air=true разрешён только после точной для генератора проверки chunk_is_definitely_air.
    void finish_generation(bool already_known_air = false,
                           bool layer_metadata_precomputed = false,
                           const std::array<uint32_t,32>* dry_cave_columns=nullptr);
    void adopt_generation_overlay(const std::vector<uint32_t>& words, uint64_t edits);
    // Construct a fresh, unpublished CPU object. No generation/decorations are replayed.
    // Caller must own the world transition, check the snapshot's freshness, and
    // insert only into an absent CPU slot. The result requires saving.
    static std::unique_ptr<Chunk> from_resident_words(int x,int y,int z,Dimension_Id dimension,
        const World_Generator& generator,std::span<const uint32_t> blocks,
        std::span<const uint32_t> meta,std::span<const uint32_t> light);

    // Used by World_Generator when per-layer occupied counts were computed during filling.
    void set_layer_block_counts(const std::array<int, Config::chunk_height>& counts) {
        for(size_t i=0;i<counts.size();++i)m_layer_block_count[i]=uint16_t(counts[i]);
    }
    void recalculate_metadata();
    void recalculate_column_heightmap();
    Chunk_Residency::ResidentMemory resident_memory()const noexcept;
    size_t heightmap_heap_bytes() const noexcept { return m_column_top_opaque.heap_bytes(); }
    int get_column_top_opaque(int x, int z) const {
        if (x < 0 || x >= Config::chunk_size || z < 0 || z >= Config::chunk_size) return -1;
        return m_column_top_opaque[static_cast<size_t>(z) * Config::chunk_size + x];
    }
    const Chunk_Height_Map& opaque_tops() const noexcept { return m_column_top_opaque; }
    void unpack_opaque_tops(std::array<int8_t,Chunk_Height_Map::count>& out) const noexcept {
        m_column_top_opaque.unpack(out);
    }
    // Bulk direct-sunlight update used by the column heightmap pass.
    bool set_all_sky_light(uint8_t level, std::array<bool, 6>& changed_faces) {
        changed_faces.fill(false);
        try {
            const bool changed=m_block_light.fill_sky(level, &changed_faces);
            if(changed)m_resolved_sky_direct_proof.reset();
            return changed;
        } catch(...) {m_resolved_sky_direct_proof.reset();throw;}
    }
    bool replace_direct_sky(std::span<const int16_t> tops,int base_y,std::array<bool,6>& changed_faces) {
        try {
            const bool changed=m_block_light.replace_direct_sky(tops,base_y,changed_faces);
            if(changed)m_resolved_sky_direct_proof.reset();
            return changed;
        } catch(...) {m_resolved_sky_direct_proof.reset();throw;}
    }
    bool apply_mesh(Chunk_Meshes meshes);
    void touch_mesh_version();

    Block_Types get_block(int x, int y, int z) const;
    // Returns true when the visible geometry needs remeshing. Replacing a fully enclosed
    // opaque cube can update world data without dirtying any mesh section.
    bool set_block(int x, int y, int z, Block_Types type);
    uint8_t get_meta(int x, int y, int z) const;
    // Меняет только метаданные (блок остаётся тем же): помечает чанк изменённым и
    // требующим перестройки меша.
    void set_meta(int x, int y, int z, uint8_t value);
    void prepare_meta_write(int x, int y, int z, uint8_t value) { m_blocks.prepare_meta_write(x,y,z,value); }
    void prepare_pair_write(Block_Types type, size_t meta_pairs, bool reuse_empty = true) {
        // Резервируем карту до первого изменения любой ячейки транзакции.
        m_column_top_opaque.prepare_write();
        m_blocks.prepare_pair_write(type, meta_pairs, reuse_empty);
    }
    const Chunk_Block_Grid& get_blocks() const { return m_blocks; }
    Chunk_Block_Grid& get_blocks_mutable() { m_overlay_reference={}; m_worker_local_light_ready=false; invalidate_optical_proof(); return m_blocks; }
    void invalidate_optical_proof() noexcept {m_worker_roofs.reset();m_optical_digest.reset();m_resolved_light_candidate.reset();m_resolved_sky_candidate.reset();m_resolved_sky_direct_proof.reset();}
    void set_optical_digest(Resolved_Light_Proof::Digest digest) noexcept {m_optical_digest=digest;}
    const auto& optical_digest() const noexcept {return m_optical_digest;}
    void set_resolved_light_candidate(std::unique_ptr<Resolved_Light_Proof::Candidate> value) noexcept {m_resolved_light_candidate=std::move(value);}
    auto take_resolved_light_candidate() noexcept {return std::move(m_resolved_light_candidate);}
    void trace_disk_channels(bool block,bool sky) noexcept {
        m_disk_trace_channels=4u|unsigned(block)|(unsigned(sky)<<1);
    }
    uint8_t take_disk_trace_channels() noexcept {return std::exchange(m_disk_trace_channels,0);}
    bool has_resolved_light_candidate() const noexcept {return bool(m_resolved_light_candidate);}
    bool has_resolved_sky_candidate() const noexcept {return bool(m_resolved_sky_candidate);}
    void set_worker_roofs(std::shared_ptr<const Light_Saved_Roofs> value) noexcept {m_worker_roofs=std::move(value);}
    auto take_worker_roofs() noexcept {return std::move(m_worker_roofs);}
    void set_resolved_sky_candidate(std::unique_ptr<Resolved_Sky_Proof::Candidate> value) noexcept {m_resolved_sky_candidate=std::move(value);}
    auto take_resolved_sky_candidate() noexcept {return std::move(m_resolved_sky_candidate);}
    void set_resolved_sky_direct_proof(Resolved_Sky_Proof::Live_Proof value) noexcept {m_resolved_sky_direct_proof=value;}
    const auto& resolved_sky_direct_proof() const noexcept {return m_resolved_sky_direct_proof;}
    void clear_resolved_sky_direct_proof() noexcept {m_resolved_sky_direct_proof.reset();}
    void assign_resolved_sky_light(std::span<const uint8_t,Chunk_Light_Grid::voxel_count> levels) {
        auto next=m_block_light;
        next.assign_resolved_sky_levels(levels);
        m_block_light=std::move(next);
        m_resolved_sky_direct_proof.reset();
    }
    void set_overlay_reference(OptiCraft::Vulkan::OverlayReference ref) noexcept {
        m_overlay_reference=std::move(ref);m_overlay_reference_version=m_blocks_version;
    }
    OptiCraft::Vulkan::OverlayReference overlay_reference() const noexcept {
        return m_overlay_reference_version==m_blocks_version?m_overlay_reference:OptiCraft::Vulkan::OverlayReference{};
    }

    uint8_t get_light(int x, int y, int z) const;
    void set_light(int x, int y, int z, uint8_t level);
    int constant_block_level() const noexcept {return m_block_light.constant_block_level();}
    void read_light_row(int y,int z,Block_ID* ids,uint8_t* levels) const noexcept {
        m_blocks.unpack_row(y,z,ids);m_block_light.read_block_row(y,z,levels);
    }
    uint8_t get_sky_light(int x, int y, int z) const { return m_block_light.get_sky(x, y, z); }
    void set_sky_light(int x, int y, int z, uint8_t level) {
        // set_sky commits only after successful densification; no second read.
        if(m_block_light.set_sky(x,y,z,level))m_resolved_sky_direct_proof.reset();
    }
    uint8_t get_packed_light(int x, int y, int z) const { return m_block_light.get(x, y, z); }
    void clear_light() { m_worker_local_light_ready=false; m_resolved_sky_direct_proof.reset(); m_block_light.fill(0); }
    void clear_block_light() { m_worker_local_light_ready=false; m_block_light.clear_block(); }
    void clear_sky_light() { m_resolved_sky_direct_proof.reset(); m_block_light.clear_sky(); }
    void set_initial_direct_sky(std::span<const uint32_t> cutoffs, int base_y) {
        m_resolved_sky_direct_proof.reset();
        m_block_light.set_initial_direct_sky(cutoffs,base_y);
    }
    bool adopt_initial_light_seeds(std::span<const uint32_t> words,
                                  std::span<const uint32_t> blocks, const uint8_t* emission) {
        m_resolved_sky_direct_proof.reset();
        return m_block_light.adopt_initial_seeds(words,blocks,emission);
    }
    bool adopt_local_block_light(std::span<const uint32_t> seeds,std::span<const uint32_t> result,
                                 std::span<const uint32_t> blocks,const bool* transparent) {
        return m_block_light.adopt_local_block_light(seeds,result,blocks,transparent);
    }
    void assign_worker_local_block_light(std::span<const uint8_t,Chunk_Light_Grid::voxel_count> levels) {
        m_block_light.assign_local_block_levels(levels);
        m_worker_local_light_ready=true;
    }
    // Optional final field is installed transactionally: compact() can allocate.
    // An allocation failure must leave the original local/sky seed intact.
    void assign_resolved_block_light(std::span<const uint8_t,Chunk_Light_Grid::voxel_count> levels) {
        auto next=m_block_light;
        next.assign_local_block_levels(levels);
        m_block_light=std::move(next);
        m_worker_local_light_ready=true;
    }
    bool take_worker_local_light_ready() noexcept {return std::exchange(m_worker_local_light_ready,false);}
    void invalidate_worker_local_light() noexcept {m_worker_local_light_ready=false;}
    void set_worker_light_cache(Initial_Sky_Cache::Snapshot cache) noexcept {m_blocks.set_initial_sky_cache(std::move(cache));}
    void compact_light() { m_block_light.compact(); }
    size_t compact_cold_light(){return m_block_light.compact_cold();}
    const Chunk_Light_Grid& get_light_grid() const { return m_block_light; }
    Initial_Sky_Cache::Snapshot take_initial_sky_cache() noexcept {return m_blocks.take_initial_sky_cache();}
    bool restore_initial_sky_cache(std::span<const uint8_t> bytes,const Initial_Sky_Cache::Context& context,
                                   std::span<const bool> transparent) {
        m_resolved_sky_direct_proof.reset();
        return Initial_Sky_Cache::restore(bytes,context,m_blocks.palette(),transparent,m_block_light);
    }

    int get_chunk_x() const { return m_chunk_x; }
    int get_chunk_y() const { return m_chunk_y; }
    int get_chunk_z() const { return m_chunk_z; }
    const Chunk_Meshes& get_meshes() const {
        static const Chunk_Meshes empty;
        return m_meshes ? *m_meshes : empty;
    }
    // World owner captures this handle; readers never access the Chunk itself.
    std::shared_ptr<const Chunk_Meshes> get_mesh_handle() const noexcept { return m_meshes; }
    uint64_t get_mesh_version() const { return m_mesh_version; }
    uint8_t get_view_ring() const { return m_view_ring; }
    uint32_t get_view_generation() const { return m_view_generation; }
    void set_view_ring(uint8_t ring, uint32_t generation) {
        m_view_ring = ring;
        m_view_generation = generation;
    }
    bool is_mesh_dirty() const { return m_is_mesh_dirty; }
    // Грязность по геометрии (блоки менялись) в отличие от одного света.
    bool is_geometry_dirty() const { return m_geometry_dirty; }
    // Грязен только свет: геометрия нетронута и можно пересобрать лишь световой объём.
    bool is_light_only_dirty() const { return m_is_mesh_dirty && !m_geometry_dirty; }
    static uint64_t allocate_geometry_version();
    bool is_modified() const { return m_is_modified; }
    // Вызывать для изменений, выполненных пакетно или в обход Chunk::set_block/set_meta.
    void mark_modified() { m_is_modified = true; m_work_snapshot_needed = true; ++m_work_snapshot_epoch; }
    // Сбрасывает признак пользовательской правки при создании или загрузке исходного состояния.
    void clear_modified() { m_is_modified = false; m_work_snapshot_needed = false; }
    bool needs_work_snapshot() const noexcept { return m_work_snapshot_needed; }
    uint64_t work_snapshot_epoch() const noexcept { return m_work_snapshot_epoch; }
    // Only after a successful parked barrier or a matching durable writer receipt.
    void confirm_work_snapshot() noexcept { m_work_snapshot_needed = false; }
    // Геометрия изменилась. light_reason = true — полная пересборка вызвана светом (блочный свет запечён
    // в квады либо откат): геометрию блоков это не меняет, но флаг грязности поднимаем, чтобы задача прошла.
    void mark_mesh_dirty(bool light_reason = false) {
        m_is_mesh_dirty = true;
        if (!light_reason) {
            m_geometry_dirty = true;
            m_dirty_section_mask = static_cast<uint8_t>((1u << Config::chunk_section_count) - 1u);
        }
        ++m_dirty_epoch;
        s_dirty_events.fetch_add(1, std::memory_order_relaxed);
    }

    // Block edits normally invalidate one 8-block-high section. A block on a section's
    // horizontal seam can also expose/hide a vertical face in its neighbour section, so include
    // that adjacent section. Chunk-border neighbours are still invalidated by Chunk_Manager.
    void mark_section_mesh_dirty(int local_y) {
        m_is_mesh_dirty = true;
        m_geometry_dirty = true;
        const int section = std::clamp(local_y / Config::chunk_section_height,
                                       0, Config::chunk_section_count - 1);
        m_dirty_section_mask |= static_cast<uint8_t>(1u << section);
        if (local_y % Config::chunk_section_height == 0 && section > 0)
            m_dirty_section_mask |= static_cast<uint8_t>(1u << (section - 1));
        if (local_y % Config::chunk_section_height == Config::chunk_section_height - 1 &&
            section + 1 < Config::chunk_section_count)
            m_dirty_section_mask |= static_cast<uint8_t>(1u << (section + 1));
        ++m_dirty_epoch;
        s_dirty_events.fetch_add(1, std::memory_order_relaxed);
    }

    uint8_t get_dirty_section_mask() const { return m_dirty_section_mask; }
    // Свет изменился. Ближний чанк с одной солид-геометрией пересобирает только световой объём: квады не
    // трогаем. Иначе свет запечён в квады (дальний LOD, чанк с жидкостью/флорой/формами, откат) — полная пересборка.
    void mark_light_dirty() {
        const bool volume_path = Config::use_gpu_light_volume() && get_meshes().lod_stride == 1 &&
                                 (get_meshes().gpu_kinds & static_cast<uint8_t>(~1u)) == 0u &&
                                 get_meshes().geometry_version != 0u;
        if (!volume_path) {
            mark_mesh_dirty(true);
            return;
        }
        m_is_mesh_dirty = true;
        ++m_dirty_epoch;
        s_dirty_events.fetch_add(1, std::memory_order_relaxed);
    }
    // Сколько раз ЛЮБОЙ чанк помечали грязным: менеджер по нему узнаёт, что скан грязных чанков
    // можно пропустить (с прошлого скана никто не стал грязным).
    static uint64_t dirty_event_count() { return s_dirty_events.load(std::memory_order_relaxed); }
    uint64_t get_dirty_epoch() const { return m_dirty_epoch; }
    // Independent event clock: a later light/LOD update must not erase edit priority.
    void mark_interactive_mesh() {
        mark_mesh_dirty();
        m_interactive_mesh_epoch = s_interactive_events.fetch_add(1, std::memory_order_relaxed)+1;
    }
    uint64_t interactive_mesh_epoch() const noexcept { return m_interactive_mesh_epoch; }
    static uint64_t interactive_event_count() noexcept { return s_interactive_events.load(std::memory_order_relaxed); }
    // Номер последней поставленной задачи пересборки меша этого чанка. Результат более старой задачи
    // (например, поставленной до срочной пересборки после правки блока) отбрасывается.
    uint64_t next_mesh_seq() { return ++m_mesh_seq_issued; }
    uint64_t get_mesh_seq_issued() const { return m_mesh_seq_issued; }
    uint64_t get_instance_id() const { return m_instance_id; }
    uint64_t get_blocks_version() const { return m_blocks_version; }
    bool is_empty() const;
    bool has_blocks() const {
        for (const int count : m_layer_block_count) {
            if (count != 0) return true;
        }
        return false;
    }

    glm::vec3 get_world_position(int local_x, int local_y, int local_z) const;
};

#endif // OPTICRAFT_CHUNK_H
