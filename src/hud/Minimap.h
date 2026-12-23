#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <glm/glm.hpp>
#include "input/Minimap_Panel_Input.h"
class Chunk_Manager;

// Owner-thread map of published block grids. No worldgen fallback, no chunk pins,
// no GPU wait/readback. Tiles are sampled at a fixed 4-block resolution.
class Minimap {
public:
    static constexpr int cells=48, tile_cells=8, sample_step=4;
    enum class Mode { Auto, Surface, Cave };
    enum class Kind : uint8_t { Point, Passive, Hostile, Boss, Item, Other };
    struct Marker { glm::vec3 pos; uint32_t color; std::string name; Kind kind=Kind::Point; bool shown=true, global=true, temporary=false; std::string group="Default", symbol; };
    enum class Panel { None, Settings, Waypoints };
    struct View {
        std::array<uint32_t,cells*cells> pixels{};
        std::vector<Marker> markers; // x,z are screen cell coordinates, y is distance/unused
        glm::vec2 direction{0,-1};
        glm::vec2 north{0,-1};
        std::optional<glm::vec2> cursor_delta{glm::vec2(0)};
        std::string caption, coordinates;
        bool enlarged=false, list=false, circle=false;
        std::vector<std::string> waypoint_lines, info_lines;
        bool icons=false, names=false;
        int size_setting=1, anchor=1, offset_x=0, offset_y=0;
        bool center_large=false;
    };
    struct Panel_View : Minimap_Panel_Input::Display {
        std::string title;
        std::vector<std::string> lines;
    };
    struct Presentation {
        std::optional<View> map;
        std::optional<Panel_View> panel;
        std::vector<Marker> labels;
    };
    [[nodiscard]] std::shared_ptr<const Presentation> capture_presentation(
        glm::vec3 player, glm::vec3 front, const std::vector<Marker>& entities,
        bool allowed, bool show_gameplay) const;
    bool enabled=true, radar=true, rotating=false, enlarged=false, list=false, circle=false, grid=false, world_labels=true;
    Mode mode=Mode::Auto;
    bool coordinates=true, biome_info=false, light_info=false, time_info=false, angles_info=false;
    bool time_12h=false, accurate_colors=false, terrain_depth=true, terrain_slopes=false, light_overlay=false, icons=false, names=false, fair_play=false, keep_deaths=false, show_waypoints=true, center_large=false;
    int required_item=-1, size_setting=1, anchor=1, offset_x=0, offset_y=0, radar_mask=31, roof_threshold=7, local_distance=256, light_min=0, light_max=7;
    std::string active_group="All";
    Panel panel=Panel::None;
    int selection=0;
    std::string information_biome, information_light, information_time, information_angles;
    ~Minimap();
    std::vector<std::string> settings_lines() const;
    void adjust_setting(int row,int direction);
    std::vector<const Marker*> ordered_waypoints(glm::vec3 p) const;
    std::vector<Marker> visible_waypoints(glm::vec3 p) const;
    void cycle_group(int direction);
    bool edit_named(const std::string& name,const std::function<void(Marker&)>& edit);
    bool add_temporary(glm::vec3 p,const std::string& name);
    bool set_option(const std::string& key,const std::string& value);
    void write_options(std::ostream& out) const;
    void flush_tiles(bool wait=false);
    struct Checkpoint_Tiles {std::filesystem::path path;std::vector<char> bytes;};
    // Only visual cache bytes; capture on the parked/owner thread without
    // waiting for the previous optional tile writer or changing dirty state.
    std::optional<Checkpoint_Tiles> capture_checkpoint_tiles()const;
    int sort_order=0;
    int zoom=1; // 2,4,8 blocks per screen cell
    static int floor_div(int x,int divisor);
    static glm::vec2 project(glm::vec2 delta,glm::vec2 front,bool rotate);
    void bind(const std::filesystem::path& path,uint32_t seed);
    void reset();
    using GpuTile = std::function<bool(int,int,std::array<uint32_t,64>&)>;
    using GpuCaveTile = std::function<bool(int,int,int,std::array<uint32_t,64>&)>;
    void tick(const Chunk_Manager& world,glm::vec3 player,const GpuTile& gpu={},const GpuCaveTile& gpuCave={});
    [[nodiscard]] uint32_t survey_pixel(int cell_x,int cell_z) const;
    bool surface_scanning()const{return enabled&&initialized_&&!cave_;}
    void warm_survey(const Chunk_Manager& world,glm::vec3 position,unsigned slot);
    void add_waypoint(glm::vec3 p,bool death=false);
    void remove_nearest(glm::vec3 p);
    bool add_named(glm::vec3 p,const std::string& name);
    bool remove_named(const std::string& name);
    bool rename_named(const std::string& old_name,const std::string& new_name);
    const Marker* find_named(const std::string& name) const;
    View view(glm::vec3 player,glm::vec3 front,const std::vector<Marker>& entities) const;
    size_t tile_count() const {return surface_.size()+caves_.size();}
    const std::vector<Marker>& waypoints() const {return waypoints_;}
private:
    friend struct MinimapTestAccess;
    struct Tile { std::array<uint32_t,64> pixels{}, accurate_pixels{}; std::array<int16_t,64> heights{}; std::array<uint8_t,64> light{}; uint64_t signature=0; uint64_t used=0; bool ready=false; };
    using Key=std::pair<int,int>;
    using Cache=std::map<Key,Tile>;
    Cache surface_,caves_;
    std::vector<Key> scan_;
    std::vector<Marker> waypoints_;
    std::filesystem::path path_;
    uint32_t seed_=0;
    uint64_t clock_=0;
    size_t cursor_=0;
    int center_x_=0, center_z_=0, cave_y_=0, scan_radius_=0;
    bool initialized_=false,cave_=false, tiles_dirty_=false;
    std::future<void> tile_save_;
    void load_tiles();
    std::filesystem::path tile_path() const;
    bool waypoint_visible(const Marker& m,glm::vec3 p) const;
    void save() const;
    void refresh(Cache& cache,const Chunk_Manager& world,Key key,bool cave,const GpuTile& gpu,const GpuCaveTile& gpuCave);
    static uint32_t color_for(uint16_t id,int y,bool accurate=false);
};
