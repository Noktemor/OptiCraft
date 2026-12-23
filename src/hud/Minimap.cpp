#include "world/structures/Stone_Borer_Nest.h"
#include "hud/Minimap.h"
#include "world/storage/Minimap_Tile_Bytes.h"
#include "hud/Minimap_Palette.h"
#include "world/chunks/Chunk_Manager.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <limits>
#include <chrono>
#include <stdexcept>

namespace {
constexpr uint32_t unknown=0x202631, cave_wall=0x303039;
constexpr int max_tiles=768, max_surface_tiles=int(Minimap_Tile_Bytes::max_tiles);
constexpr int16_t no_height=std::numeric_limits<int16_t>::min();
constexpr uint8_t no_light=255;
uint64_t mix(uint64_t h,uint64_t v){return (h^v)*1099511628211ull;}
bool visible(Block_Types b){
    if(b==Block_Types::Air)return false;
    const auto& p=get_block_props(b);
    return p.is_solid || p.state==Block_State::Liquid;
}
}
int Minimap::floor_div(int x,int d){const int q=x/d;return q-(x%d<0);}
glm::vec2 Minimap::project(glm::vec2 d,glm::vec2 f,bool rotate){
    if(!rotate)return d;
    const float len=glm::length(f);f=len>0.001f?f/len:glm::vec2(0,-1);
    return {glm::dot(d,glm::vec2(-f.y,f.x)),-glm::dot(d,f)};
}
Minimap::~Minimap(){try{flush_tiles(true);}catch(...){}}
void Minimap::reset(){flush_tiles(true);tiles_dirty_=false;panel=Panel::None;selection=0;active_group="All";cave_=false;information_biome.clear();information_light.clear();information_time.clear();information_angles.clear();surface_.clear();caves_.clear();scan_.clear();waypoints_.clear();path_.clear();initialized_=false;cursor_=0;clock_=0;list=false;}
void Minimap::bind(const std::filesystem::path& path,uint32_t seed){
    if(path_==path && seed_==seed)return;
    reset();path_=path;seed_=seed;
    load_tiles();
    std::ifstream in(path_);std::string magic;uint32_t stored=0;
    if(!(in>>magic>>stored)||(magic!="OCMAP1"&&magic!="OCMAP2")||stored!=seed)return;
    while(waypoints_.size()<4096){
        Marker m;
        if(!(in>>m.pos.x>>m.pos.y>>m.pos.z>>m.color>>std::quoted(m.name)))break;
        if(magic=="OCMAP2"&&!(in>>m.shown>>m.global>>std::quoted(m.group)>>std::quoted(m.symbol)))break;
        if(std::isfinite(m.pos.x)&&std::isfinite(m.pos.y)&&std::isfinite(m.pos.z)&&m.name.size()<=80&&m.group.size()<=40&&m.symbol.size()<=3)waypoints_.push_back(m);
    }
}
void Minimap::save() const{
    if(path_.empty())return;
    auto tmp=path_;tmp+=".tmp";
    {std::ofstream out(tmp,std::ios::trunc);if(!out)return;out<<"OCMAP2 "<<seed_<<'\n'<<std::setprecision(9);
    for(const auto& m:waypoints_)if(!m.temporary)out<<m.pos.x<<' '<<m.pos.y<<' '<<m.pos.z<<' '<<m.color<<' '<<std::quoted(m.name)<<' '<<m.shown<<' '<<m.global<<' '<<std::quoted(m.group)<<' '<<std::quoted(m.symbol)<<'\n';
    out.close();if(!out)return;}
    std::error_code ec;std::filesystem::rename(tmp,path_,ec);
}
void Minimap::add_waypoint(glm::vec3 p,bool death){
    if(path_.empty())return;
    if(death){if(keep_deaths){for(auto& m:waypoints_)if(m.name=="Death"){unsigned n=1;while(find_named("Death "+std::to_string(n)))++n;m.name="Death "+std::to_string(n);break;}}else std::erase_if(waypoints_,[](const Marker& m){return m.name=="Death";});}
    if(waypoints_.size()>=4096)return;
    std::string name="Death";
    if(!death){for(unsigned n=1;;++n){name="Point "+std::to_string(n);if(std::none_of(waypoints_.begin(),waypoints_.end(),[&](const Marker& m){return m.name==name;}))break;}}
    waypoints_.push_back({p,death?0xe05aefu:0x55e5edu,name});if(!death&&active_group!="All")waypoints_.back().group=active_group;if(death)waypoints_.back().symbol="X";save();
}
const Minimap::Marker* Minimap::find_named(const std::string& name) const {
    auto it=std::find_if(waypoints_.begin(),waypoints_.end(),[&](const Marker& m){return m.name==name;});return it==waypoints_.end()?nullptr:&*it;
}
bool Minimap::add_named(glm::vec3 p,const std::string& name){
    if(path_.empty()||name.empty()||name.size()>40||name=="Death"||find_named(name)||waypoints_.size()>=4096)return false;
    if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))return false;
    waypoints_.push_back({p,0x55e5edu,name});if(active_group!="All")waypoints_.back().group=active_group;save();return true;
}
bool Minimap::remove_named(const std::string& name){auto n=std::erase_if(waypoints_,[&](const Marker& m){return m.name==name;});if(n)save();return n!=0;}
bool Minimap::rename_named(const std::string& old_name,const std::string& new_name){
    if(new_name.empty()||new_name.size()>40||new_name=="Death"||find_named(new_name))return false;
    for(auto& m:waypoints_)if(m.name==old_name){m.name=new_name;save();return true;}return false;
}
void Minimap::remove_nearest(glm::vec3 p){
    if(waypoints_.empty())return;
    auto dist=[&](const Marker& m){return glm::length(glm::vec2(m.pos.x-p.x,m.pos.z-p.z));};
    auto it=std::min_element(waypoints_.begin(),waypoints_.end(),[&](const Marker&a,const Marker&b){return dist(a)<dist(b);});
    if(dist(*it)<=float(cells*(2<<zoom)/2)){waypoints_.erase(it);save();}
}
uint32_t Minimap::color_for(uint16_t id,int y,bool accurate){
    id=static_cast<uint16_t>(Stone_Borer_Nest::disguise(static_cast<Block_Types>(id)));
    using B=Block_Types;auto b=static_cast<B>(id);uint32_t c=0x89867e;
    switch(b){
    case B::Water:c=0x376fbd;break;case B::Lava:c=0xf17b28;break;
    case B::Grass:case B::Moss:case B::Slime_Grass:c=0x62954a;break;
    case B::Dirt:case B::Mud:case B::Farmland:case B::Farmland_Wet:c=0x886348;break;
    case B::Sand:c=0xddce8c;break;case B::Red_Sand:c=0xb87248;break;
    case B::Snow_Block:c=0xe9eff5;break;case B::Ice:c=0x8fbedc;break;
    case B::Deep_Stone:case B::Mantle_Stone:c=0x4e4d53;break;
    case B::Nether_Rock:c=0x8b4543;break;case B::Basalt:c=0x56505a;break;case B::End_Stone:c=0xd9d3a2;break;
    case B::Oak_Leaf:case B::Birch_Leaves:case B::Spruce_Leaves:case B::Jungle_Leaves:case B::Acacia_Leaves:case B::Slimewood_Leaves:
    case B::Beech_Leaves:case B::Redwood_Leaves:case B::Mangrove_Leaves:case B::Willow_Leaves:case B::Skywood_Leaves:case B::Glowwood_Leaves:case B::Baobab_Leaves:case B::Palm_Leaves:case B::Cherry_Leaves:case B::Aspen_Leaves:c=0x386e39;break;
    default:{const auto& p=get_block_props(id);if(p.name.find("Plank")!=std::string::npos||p.name.find("Log")!=std::string::npos)c=0xa17b4e;break;}}
    if(accurate){auto it=std::lower_bound(std::begin(minimap_palette),std::end(minimap_palette),id,[](const auto& item,uint16_t key){return item.first<key;});if(it!=std::end(minimap_palette)&&it->first==id)c=it->second;}
    // Quantized altitude tint keeps adjacent equal-color cells batchable.
    int shade=std::clamp(floor_div(y,24),-5,6)*3;
    auto ch=[&](int s){return uint32_t(std::clamp(int((c>>s)&255)+shade,0,255));};
    return (ch(16)<<16)|(ch(8)<<8)|ch(0);
}
void Minimap::refresh(Cache& cache,const Chunk_Manager& world,Key key,bool cave,const GpuTile& gpu,const GpuCaveTile& gpuCave){
    constexpr int count=Config::world_height_chunks;
    std::array<const Chunk*,count> chunks{};uint64_t sig=1469598103934665603ull;bool any=false;
    int hi=cave?std::min(Config::world_max_y,cave_y_+3):Config::world_max_y;
    int lo=cave?std::max(Config::world_min_y,cave_y_-12):Config::world_min_y;
    if(hi<lo)return;
    for(int cy=floor_div(hi,32);cy>=floor_div(lo,32);--cy){
        auto* c=world.get_chunk(key.first,cy,key.second);chunks[cy-Config::world_min_chunk_y]=c;
        sig=mix(sig,c?c->get_instance_id():0);sig=mix(sig,c?c->get_blocks_version():0);any|=c!=nullptr;
    }
    if(!any||(cave&&!chunks[floor_div(cave_y_,32)-Config::world_min_chunk_y])){ // GPU-only columns: compact resident summaries, not procedural estimates
        if((!cave&&gpu)||(cave&&gpuCave)){std::array<uint32_t,64> samples{};if(cave?gpuCave(key.first,key.second,cave_y_,samples):gpu(key.first,key.second,samples)){
            auto& t=cache[key];t.used=clock_;auto before=t.pixels;auto before_accurate=t.accurate_pixels;auto before_heights=t.heights;bool was_ready=t.ready;t.ready=true;t.signature=0;
            for(size_t i=0;i<samples.size();++i){auto v=samples[i];t.heights[i]=v==0xffffffffu?cave_y_:v?int(v>>16)+Config::world_min_y-1:no_height;t.light[i]=no_light;t.pixels[i]=v==0xffffffffu?cave_wall:v?color_for(uint16_t(v),t.heights[i]):unknown;t.accurate_pixels[i]=v==0xffffffffu?cave_wall:v?color_for(uint16_t(v),t.heights[i],true):unknown;}
            if(!cave&&(!was_ready||before!=t.pixels||before_accurate!=t.accurate_pixels||before_heights!=t.heights))tiles_dirty_=true;
            if(cache.size()>(cave?max_tiles:max_surface_tiles)){auto oldest=std::min_element(cache.begin(),cache.end(),[](const auto&a,const auto&b){return a.second.used<b.second.used;});cache.erase(oldest);}
        }}
        return;
    }
    auto& t=cache[key];auto elapsed=clock_-t.used;t.used=clock_;if(t.ready&&t.signature==sig&&(!light_overlay||elapsed<20))return;
    auto before=t.pixels;auto before_heights=t.heights;auto before_accurate=t.accurate_pixels;bool was_ready=t.ready;
    auto at=[&](int x,int y,int z)->Block_Types{const auto* c=chunks[floor_div(y,32)-Config::world_min_chunk_y];return c?c->get_block(x,y-floor_div(y,32)*32,z):Block_Types::Air;};
    for(int iz=0;iz<8;++iz)for(int ix=0;ix<8;++ix){
        int x=ix*4+2,z=iz*4+2;uint32_t color=unknown;int height=no_height;uint16_t block_id=0;
        if(cave){
            const int y=std::clamp(cave_y_,lo,hi);
            const auto* c=chunks[floor_div(y,32)-Config::world_min_chunk_y];
            if(c&&visible(at(x,y,z))){color=cave_wall;height=y;}
            else if(c){for(int q=y-1;q>=lo;--q){if(!chunks[floor_div(q,32)-Config::world_min_chunk_y])break;auto b=at(x,q,z);if(visible(b)){color=color_for(static_cast<uint16_t>(b),q);height=q;block_id=uint16_t(b);break;}}}
        }else{
            for(int cy=floor_div(hi,32);cy>=floor_div(lo,32);--cy){const auto* c=chunks[cy-Config::world_min_chunk_y];if(!c)continue;
                const int top=std::min(hi,cy*32+31),bottom=std::max(lo,cy*32);
                const auto& grid=c->get_blocks();
                if(grid.is_uniform()){const auto b=grid.uniform_block();if(visible(b)){color=color_for(static_cast<uint16_t>(b),top);height=top;block_id=uint16_t(b);break;}continue;}
                for(int y=top;y>=bottom;--y){const auto b=c->get_block(x,y-cy*32,z);if(visible(b)){color=color_for(static_cast<uint16_t>(b),y);height=y;block_id=uint16_t(b);break;}}
                if(color!=unknown)break;
            }
        }
        const int index=iz*8+ix;t.pixels[index]=color;t.accurate_pixels[index]=block_id?color_for(block_id,height,true):color;t.heights[index]=height;t.light[index]=no_light;
        if(height!=no_height&&color!=cave_wall&&height<Config::world_max_y){int yy=height+1,cy=floor_div(yy,32);if(const auto* c=world.get_chunk(key.first,cy,key.second))t.light[index]=c->get_light(x,yy-cy*32,z);}
    }
    t.signature=sig;t.ready=true;
    if(!cave&&(!was_ready||before!=t.pixels||before_heights!=t.heights||before_accurate!=t.accurate_pixels))tiles_dirty_=true;
    if(cache.size()>(cave?max_tiles:max_surface_tiles)){auto oldest=std::min_element(cache.begin(),cache.end(),[](const auto&a,const auto&b){return a.second.used<b.second.used;});cache.erase(oldest);}
}
void Minimap::tick(const Chunk_Manager& world,glm::vec3 p,const GpuTile& gpu,const GpuCaveTile& gpuCave){
    if(!enabled)return;++clock_;
    const int x=int(std::floor(p.x)),z=int(std::floor(p.z)),y=std::clamp(int(std::floor(p.y))+1,Config::world_min_y,Config::world_max_y);
    const int cx=floor_div(x,32),cz=floor_div(z,32);
    bool cave=!fair_play&&mode==Mode::Cave;
    if(!fair_play&&mode==Mode::Auto){ // require a nearby roof in a published section, not procedural terrain
        for(int q=y+1;q<=std::min(y+16,Config::world_max_y);++q){int cover=0;
            for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx){int wx=x+dx,wz=z+dz,ax=floor_div(wx,32),az=floor_div(wz,32),ay=floor_div(q,32);auto* c=world.get_chunk(ax,ay,az);if(!c)continue;
                auto b=c->get_block(wx-ax*32,q-ay*32,wz-az*32);if(get_block_props(b).is_opaque&&visible(b))++cover;}
            if(cover>=roof_threshold){cave=true;break;}}
    }
    const int band=y;const int radius=(cells*(2<<zoom)/2+31)/32+2;
    if(!initialized_||cx!=center_x_||cz!=center_z_||radius!=scan_radius_||cave!=cave_||(cave&&band!=cave_y_)){
        if(cave&&band!=cave_y_)caves_.clear();
        initialized_=true;center_x_=cx;center_z_=cz;scan_radius_=radius;cave_=cave;cave_y_=band;scan_.clear();cursor_=0;
        for(int dz=-radius;dz<=radius;++dz)for(int dx=-radius;dx<=radius;++dx)scan_.emplace_back(cx+dx,cz+dz);
        std::stable_sort(scan_.begin(),scan_.end(),[&](Key a,Key b){auto d=[&](Key k){int dx=k.first-cx,dz=k.second-cz;return dx*dx+dz*dz;};return d(a)<d(b);});
    }
    auto& cache=cave_?caves_:surface_;
    // Bound owner-thread work independently of FPS and world size.
    for(int i=0;i<3&&!scan_.empty();++i){refresh(cache,world,scan_[cursor_],cave_,gpu,gpuCave);cursor_=(cursor_+1)%scan_.size();}
    if(clock_%200==0)flush_tiles();
}
uint32_t Minimap::survey_pixel(int x,int z) const{
    const int tx=floor_div(x,tile_cells),tz=floor_div(z,tile_cells);
    const auto tile=surface_.find({tx,tz});
    if(tile==surface_.end()||!tile->second.ready)return 0;
    const int at=(z-tz*tile_cells)*tile_cells+x-tx*tile_cells;
    return tile->second.heights[at]==no_height?0:tile->second.pixels[at];
}
void Minimap::warm_survey(const Chunk_Manager& world,glm::vec3 p,unsigned slot){
    const int cx=Minimap::floor_div(int(std::floor(p.x)),32),cz=Minimap::floor_div(int(std::floor(p.z)),32);
    refresh(surface_,world,{cx+int(slot%3)-1,cz+int((slot/3)%3)-1},false,{},{});
}
Minimap::View Minimap::view(glm::vec3 p,glm::vec3 front,const std::vector<Marker>& entities) const{
    View v;v.enlarged=enlarged;v.icons=icons;v.names=names;v.size_setting=size_setting;v.anchor=anchor;v.offset_x=offset_x;v.offset_y=offset_y;v.center_large=center_large;v.list=list;v.circle=circle;v.caption=cave_?"Cave":"Surface";v.caption+="  1:"+std::to_string(2<<zoom);
    if(coordinates)v.coordinates=std::to_string(int(std::floor(p.x)))+", "+std::to_string(int(std::floor(p.y)))+", "+std::to_string(int(std::floor(p.z)));
    if(biome_info&&!information_biome.empty())v.info_lines.push_back(information_biome);if(light_info)v.info_lines.push_back(information_light);if(time_info)v.info_lines.push_back(information_time);if(angles_info)v.info_lines.push_back(information_angles);
    glm::vec2 f(front.x,front.z);float l=glm::length(f);f=l>0.001f?f/l:glm::vec2(0,-1);glm::vec2 right(-f.y,f.x);
    v.direction=project(f,f,rotating);v.north=project({0,-1},f,rotating);
    const auto& cache=cave_?caves_:surface_;const float step=float(2<<zoom);
    for(int z=0;z<cells;++z)for(int x=0;x<cells;++x){
        glm::vec2 d((x+0.5f-cells/2)*step,(z+0.5f-cells/2)*step);if(rotating)d=right*d.x-f*d.y;
        int wx=int(std::floor(p.x+d.x)),wz=int(std::floor(p.z+d.y));int cx=floor_div(wx,32),cz=floor_div(wz,32);
        const auto it=cache.find({cx,cz});uint32_t color=unknown;
        if(it!=cache.end()&&it->second.ready){const auto& t=it->second;int idx=((wz-cz*32)/4)*8+(wx-cx*32)/4;color=accurate_colors?t.accurate_pixels[idx]:t.pixels[idx];int height=t.heights[idx],shade=0;
            if(height!=no_height&&color!=unknown&&color!=cave_wall){if(!terrain_depth)shade-=std::clamp(floor_div(height,24),-5,6)*3;
                if(terrain_slopes){int nx=wx-4,nc=floor_div(nx,32);auto ni=cache.find({nc,cz});if(ni!=cache.end()&&ni->second.ready){int nh=ni->second.heights[((wz-cz*32)/4)*8+(nx-nc*32)/4];if(nh!=no_height)shade+=std::clamp((height-nh)*3,-24,24);}}
                auto ch=[&](int s){return uint32_t(std::clamp(int((color>>s)&255)+shade,0,255));};color=(ch(16)<<16)|(ch(8)<<8)|ch(0);
                if(light_overlay&&t.light[idx]>=light_min&&t.light[idx]<=light_max)color=((color&0xfefefe)>>1)+0x600020;
            }}
        if(grid&&((wx-cx*32)<int(step)||(wz-cz*32)<int(step)))color=(color&0xfefefeu)>>1;
        if(circle&&glm::length(glm::vec2(x+.5f-cells/2,z+.5f-cells/2))>cells/2.f)color=0;v.pixels[z*cells+x]=color;
    }
    auto add=[&](const Marker& m,bool waypoint){glm::vec2 d=project({m.pos.x-p.x,m.pos.z-p.z},f,rotating)/step;const float lim=cells/2-2;
        if(!waypoint&&(std::abs(d.x)>lim||std::abs(d.y)>lim||(cave_&&std::abs(m.pos.y-p.y)>12)))return;
        if(circle&&!waypoint&&glm::length(d)>lim)return;
        if(waypoint){float scale=(circle?glm::length(d):std::max(std::abs(d.x),std::abs(d.y)))/lim;if(scale>1)d/=scale;}
        auto a=m;a.pos={d.x+cells/2,m.pos.y,d.y+cells/2};v.markers.push_back(std::move(a));};
    if(radar&&!fair_play)for(const auto& m:entities){if(v.markers.size()>=512)break;if(m.kind!=Kind::Point&&!(radar_mask&(1<<(int(m.kind)-1))))continue;add(m,false);}
    for(const auto& m:waypoints_){if(!waypoint_visible(m,p))continue;if(v.markers.size()<768)add(m,true);if(list){int d=int(glm::length(glm::vec2(m.pos.x-p.x,m.pos.z-p.z)));v.waypoint_lines.push_back(m.name+"  "+std::to_string(d)+"m");}}
    return v;
}

std::shared_ptr<const Minimap::Presentation> Minimap::capture_presentation(
    glm::vec3 p, glm::vec3 front, const std::vector<Marker>& entities,
    bool allowed, bool show_gameplay) const {
    const bool show_map=show_gameplay && enabled && allowed;
    if (!show_map && panel==Panel::None) return {};
    auto frame=std::make_shared<Presentation>();
    if (show_map) {
        frame->map.emplace(view(p,front,entities));
        if (world_labels) frame->labels=visible_waypoints(p);
    }
    if (panel!=Panel::None) {
        auto& v=frame->panel.emplace();
        v.settings=panel==Panel::Settings;
        v.selection=selection;
        v.title=v.settings?"MINIMAP SETTINGS":"WAYPOINTS - "+active_group;
        if (v.settings) v.lines=settings_lines();
        else for (const auto* m:ordered_waypoints(p)) {
            std::string line=(m->shown?"[+] ":"[-] ")+m->name+" / "+m->group+
                (m->global?" / global":" / local")+(m->temporary?" / temp":"");
            line+=" / "+std::to_string(int(glm::length(m->pos-p)))+"m";
            v.names.push_back(m->name);
            v.lines.push_back(std::move(line));
        }
        v.rows=static_cast<int>(v.lines.size());
    }
    return frame;
}

std::filesystem::path Minimap::tile_path() const {auto p=path_;p+=".tiles";return p;}
void Minimap::load_tiles(){
    std::ifstream in(tile_path(),std::ios::binary);uint32_t magic=0,seed=0,count=0;
    auto read=[&](auto& v){return bool(in.read(reinterpret_cast<char*>(&v),sizeof(v)));};
    if(!read(magic)||!read(seed)||!read(count)||magic!=Minimap_Tile_Bytes::magic||seed!=seed_||count>max_surface_tiles)return;
    Cache loaded;for(uint32_t i=0;i<count;++i){int32_t x,z;Tile t;if(!read(x)||!read(z)||!read(t.pixels)||!read(t.accurate_pixels)||!read(t.heights))return;
        t.light.fill(no_light);t.ready=true;loaded[{x,z}]=t;}
    surface_=std::move(loaded);
}
std::optional<Minimap::Checkpoint_Tiles> Minimap::capture_checkpoint_tiles()const{
    if(path_.empty()||(!tiles_dirty_&&!tile_save_.valid()))return {};
    return Checkpoint_Tiles{tile_path(),Minimap_Tile_Bytes::encode(seed_,surface_)};
}
void Minimap::flush_tiles(bool wait){
    if(tile_save_.valid()){
        if(!wait&&tile_save_.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
        try{tile_save_.get();}catch(...){tiles_dirty_=true;}
    }
    if(!tiles_dirty_||path_.empty())return;
    try{
        const auto path=tile_path();
        if(Minimap_Tile_Bytes::checkpoint_enabled()){
            auto write=[path,bytes=Minimap_Tile_Bytes::encode(seed_,surface_)](){
                auto tmp=path;tmp+=".tmp";std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
                out.write(bytes.data(),std::streamsize(bytes.size()));
                out.close();if(!out)throw std::runtime_error("Minimap tile write failed");std::filesystem::rename(tmp,path);
            };
            if(wait)write();else tile_save_=std::async(std::launch::async,std::move(write));
        }else{
            auto write=[path,snapshot=surface_,seed=seed_]() {
                auto tmp=path;tmp+=".tmp";std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
                auto put=[&](const auto& v){out.write(reinterpret_cast<const char*>(&v),sizeof(v));};
                uint32_t magic=Minimap_Tile_Bytes::magic,count=uint32_t(snapshot.size());put(magic);put(seed);put(count);
                for(const auto& [key,t]:snapshot){int32_t x=key.first,z=key.second;put(x);put(z);put(t.pixels);put(t.accurate_pixels);put(t.heights);}
                out.close();if(!out)throw std::runtime_error("Minimap tile write failed");std::filesystem::rename(tmp,path);
            };
            if(wait)write();else tile_save_=std::async(std::launch::async,std::move(write));
        }
        tiles_dirty_=false;
    }catch(...){tiles_dirty_=true;}
}
bool Minimap::edit_named(const std::string& name,const std::function<void(Marker&)>& edit){
    for(auto& m:waypoints_)if(m.name==name){auto next=m;edit(next);if(next.name!=m.name||next.group.empty()||next.group.size()>40||next.symbol.size()>3||next.color>0xffffff||!std::isfinite(next.pos.x)||!std::isfinite(next.pos.y)||!std::isfinite(next.pos.z)||glm::any(glm::greaterThan(glm::abs(next.pos),glm::vec3(100000000.f))))return false;m=std::move(next);save();return true;}return false;
}
bool Minimap::add_temporary(glm::vec3 p,const std::string& name){if(path_.empty()||name.empty()||name.size()>40||name=="Death"||find_named(name)||waypoints_.size()>=4096||!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))return false;Marker m{p,0x55e5edu,name};m.temporary=true;if(active_group!="All")m.group=active_group;waypoints_.push_back(std::move(m));return true;}
bool Minimap::waypoint_visible(const Marker& m,glm::vec3 p) const{return show_waypoints&&m.shown&&(active_group=="All"||m.group==active_group)&&(m.global||glm::length(glm::vec2(m.pos.x-p.x,m.pos.z-p.z))<=local_distance);}
std::vector<Minimap::Marker> Minimap::visible_waypoints(glm::vec3 p) const{std::vector<Marker> result;for(const auto& m:waypoints_)if(waypoint_visible(m,p))result.push_back(m);return result;}
std::vector<const Minimap::Marker*> Minimap::ordered_waypoints(glm::vec3 p) const{
    std::vector<const Marker*> result;for(const auto& m:waypoints_)if(active_group=="All"||m.group==active_group)result.push_back(&m);
    if(sort_order==1)std::stable_sort(result.begin(),result.end(),[&](auto a,auto b){return glm::length(a->pos-p)<glm::length(b->pos-p);});
    else if(sort_order==2)std::stable_sort(result.begin(),result.end(),[](auto a,auto b){return a->group==b->group?a->name<b->name:a->group<b->group;});
    else std::stable_sort(result.begin(),result.end(),[](auto a,auto b){return a->name<b->name;});return result;
}
void Minimap::cycle_group(int direction){std::vector<std::string> groups{"All"};for(const auto& m:waypoints_)if(std::find(groups.begin(),groups.end(),m.group)==groups.end())groups.push_back(m.group);auto it=std::find(groups.begin(),groups.end(),active_group);int i=it==groups.end()?0:int(it-groups.begin());active_group=groups[(i+int(groups.size())+(direction<0?-1:1))%groups.size()];selection=0;}
namespace {
struct MapOption{const char* key;const char* label;bool Minimap::*flag;int Minimap::*number;int min,max,step;};
constexpr MapOption options[]={
 {"enabled","Map",&Minimap::enabled,nullptr,0,1,1},{"rotation","Rotate",&Minimap::rotating,nullptr,0,1,1},{"circle","Circle",&Minimap::circle,nullptr,0,1,1},{"grid","Chunk grid",&Minimap::grid,nullptr,0,1,1},
 {"size","Size (0=small 3=auto)",nullptr,&Minimap::size_setting,0,3,1},{"anchor","Corner (0 TL 1 TR 2 BL 3 BR)",nullptr,&Minimap::anchor,0,3,1},{"offset_x","Horizontal offset (px)",nullptr,&Minimap::offset_x,-2048,2048,1},{"offset_y","Vertical offset (px)",nullptr,&Minimap::offset_y,-2048,2048,1},
 {"center_large","Center enlarged map",&Minimap::center_large,nullptr,0,1,1},{"zoom","Zoom",nullptr,&Minimap::zoom,0,2,1},{"roof","Roof threshold",nullptr,&Minimap::roof_threshold,1,9,1},{"accurate","Texture colors",&Minimap::accurate_colors,nullptr,0,1,1},{"depth","Height shading",&Minimap::terrain_depth,nullptr,0,1,1},{"slopes","Slope shading",&Minimap::terrain_slopes,nullptr,0,1,1},
 {"radar","Radar",&Minimap::radar,nullptr,0,1,1},{"radar_mask","Radar mask (1/2/4/8/16)",nullptr,&Minimap::radar_mask,0,31,1},{"icons","Radar symbols",&Minimap::icons,nullptr,0,1,1},{"names","Radar names",&Minimap::names,nullptr,0,1,1},{"fair_play","Fair play",&Minimap::fair_play,nullptr,0,1,1},
 {"waypoints","Waypoints",&Minimap::show_waypoints,nullptr,0,1,1},{"labels","World labels",&Minimap::world_labels,nullptr,0,1,1},{"local_distance","Local point range",nullptr,&Minimap::local_distance,32,8192,32},{"keep_deaths","Keep death history",&Minimap::keep_deaths,nullptr,0,1,1},
 {"required_item","Required hotbar item ID (-1 = none)",nullptr,&Minimap::required_item,-1,65535,1},{"coordinates","Coordinates",&Minimap::coordinates,nullptr,0,1,1},{"biome","Biome info",&Minimap::biome_info,nullptr,0,1,1},{"light","Light info",&Minimap::light_info,nullptr,0,1,1},{"time","Time info",&Minimap::time_info,nullptr,0,1,1},{"time_12h","12-hour clock",&Minimap::time_12h,nullptr,0,1,1},{"angles","Camera angles",&Minimap::angles_info,nullptr,0,1,1},
 {"light_overlay","Low light overlay",&Minimap::light_overlay,nullptr,0,1,1},{"light_min","Light min",nullptr,&Minimap::light_min,0,15,1},{"light_max","Light max",nullptr,&Minimap::light_max,0,15,1}};
}
std::vector<std::string> Minimap::settings_lines() const{std::vector<std::string> out;for(auto& o:options)out.push_back(std::string(o.label)+": "+(o.flag?(this->*o.flag?"ON":"OFF"):std::to_string(this->*o.number)));out.push_back(std::string("Layer: ")+(mode==Mode::Auto?"Auto":mode==Mode::Surface?"Surface":"Cave"));return out;}
void Minimap::adjust_setting(int row,int direction){if(row<0)return;if(row==int(std::size(options))){mode=Mode((int(mode)+3+(direction<0?-1:1))%3);return;}if(row>=int(std::size(options)))return;auto& o=options[row];if(o.flag)this->*o.flag=!(this->*o.flag);else this->*o.number=std::clamp(this->*o.number+(direction<0?-o.step:o.step),o.min,o.max);}
bool Minimap::set_option(const std::string& key,const std::string& value){try{size_t n;int v=std::stoi(value,&n);if(n!=value.size())return false;if(key=="mode"){mode=Mode(std::clamp(v,0,2));return true;}for(auto& o:options)if(key==o.key){if(o.flag)this->*o.flag=v!=0;else this->*o.number=std::clamp(v,o.min,o.max);return true;}}catch(...){}return false;}
void Minimap::write_options(std::ostream& out) const{for(auto& o:options)out<<"minimap_"<<o.key<<'='<<(o.flag?int(this->*o.flag):this->*o.number)<<'\n';out<<"minimap_mode="<<int(mode)<<'\n';}
