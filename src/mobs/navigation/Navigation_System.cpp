#include "mobs/navigation/Navigation_System.h"
#include "mobs/navigation/Navigation_Bounds.h"
#include "physics/Soul_Sand_Surface.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Block_Types.h"
#include "utils/configs/Config_World.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Mob_Nav {
namespace {
    glm::vec3 feet_of(Cell c) { return {c.x+0.5f,static_cast<float>(c.y),c.z+0.5f}; }
    // Unloaded space is not passable and is never a walkable surface.
    // Bit 2 already means unwalkable without providing support.
    constexpr uint8_t unknown_voxel = 4u;
    int section(int cell,int side) noexcept {return cell/side-int(cell%side<0);}
    uint8_t nav_flags(Block_Types block, bool open_door) {
        uint8_t flags = get_block_props(block).is_solid && !open_door ? 1u : 0u;
        if (block == Block_Types::Water) flags |= 2u;
        if (block == Block_Types::Lava || block == Block_Types::Fire || block == Block_Types::Cactus) flags |= 4u;
        return flags;
    }
    uint8_t nav_cell(const Chunk& chunk,int x,int y,int z){
        const auto block=chunk.get_block(x,y,z);
        return nav_flags(block,get_block_props(block).shape==Block_Shape::Door &&
                              (chunk.get_meta(x,y,z)&4u)!=0u);
    }
    float horizontal_dist2(const glm::vec3& a, const glm::vec3& b) {
        const float dx=a.x-b.x, dz=a.z-b.z;
        return dx*dx+dz*dz;
    }
}

System::System() { m_worker = std::thread(&System::run, this); }
System::~System() {
    {
        std::lock_guard lock(m_mutex);
        m_stop = true;
        m_jobs.clear();
    }
    m_cv.notify_one();
    if (m_worker.joinable()) m_worker.join();
}

void System::clear() {
    std::scoped_lock lock(m_submit_mutex, m_mutex);
    m_epoch.fetch_add(1, std::memory_order_release);
    m_pending.clear();
    m_jobs.clear();
}

uint64_t System::submit(std::weak_ptr<Reply> reply, const glm::vec3& from, const glm::vec3& to,
                        Search_Settings settings, int priority) {
    if (!valid_navigation_point(from) || !valid_navigation_point(to) || !valid_navigation_settings(settings)) return 0;
    auto target = reply.lock();
    if (!target) return 0;
    std::lock_guard submit_lock(m_submit_mutex);
    const uint64_t id = m_next_ticket++;
    // Bounded producer queue, prioritize fights and panic over idle wandering.
    if (m_pending.size() >= 192) {
        const auto it = std::max_element(m_pending.begin(),m_pending.end(),
                                         [](const Request& a,const Request& b) {return a.priority < b.priority;});
        if (it != m_pending.end() && it->priority >= priority) m_pending.erase(it);
        else return 0;
    }
    try { m_pending.push_back({std::move(reply),from,to,settings,id,m_epoch.load(),priority}); }
    catch (const std::bad_alloc&) { return 0; }
    // Register the ticket before the queue becomes visible to tick().
    { std::lock_guard reply_lock(target->mutex); target->ticket=id; target->ready=false; }
    return id;
}

System::Job System::make_snapshot(Request request, const Chunk_Manager& world) {
    Job result;
    result.request = std::move(request);
    auto bounds = navigation_bounds(result.request.from,result.request.to,result.request.settings);
    if (!bounds) return result;
    result.from = bounds->from;
    result.goal = bounds->goal;
    result.snapshot = std::move(bounds->grid);
    Grid& g = result.snapshot;
    // Read each resident section once. A route snapshot must never trigger
    // procedural terrain queries for every cell of a not-yet-loaded section.
    g.voxels.resize(static_cast<size_t>(g.sx)*g.sy*g.sz,unknown_voxel);
    constexpr int side=Config::chunk_size, height=Config::chunk_height;
    for(int cy=section(g.oy,height);cy<=section(g.oy+g.sy-1,height);++cy)
        for(int cz=section(g.oz,side);cz<=section(g.oz+g.sz-1,side);++cz)
            for(int cx=section(g.ox,side);cx<=section(g.ox+g.sx-1,side);++cx){
                const auto* chunk=world.get_chunk(cx,cy,cz);
                if(!chunk)continue;
                const int bx=cx*side,by=cy*height,bz=cz*side;
                const int x0=std::max(g.ox,bx),x1=std::min(g.ox+g.sx,bx+side);
                const int y0=std::max(g.oy,by),y1=std::min(g.oy+g.sy,by+height);
                const int z0=std::max(g.oz,bz),z1=std::min(g.oz+g.sz,bz+side);
                const auto& blocks=chunk->get_blocks();
                const auto uniform=blocks.is_uniform()?blocks.uniform_block():Block_Types::Air;
                const bool fill=blocks.is_uniform() && get_block_props(uniform).shape!=Block_Shape::Door;
                const uint8_t flags=fill?nav_flags(uniform,false):0;
                for(int y=y0;y<y1;++y)for(int z=z0;z<z1;++z){
                    auto* row=g.voxels.data()+g.index(x0,y,z);
                    if(fill)std::fill_n(row,x1-x0,flags);
                    else for(int x=x0;x<x1;++x)row[x-x0]=nav_cell(*chunk,x-bx,y-by,z-bz);
                }
            }
    return result;
}

void System::tick(const Chunk_Manager& world, const glm::vec3& focus) {
    m_focus = focus;
    // Pending requests may be submitted by several AI workers. Snapshot the world
    // without holding the producer lock; clear() may invalidate this job meanwhile.
    {
        std::lock_guard submit_lock(m_submit_mutex);
        std::erase_if(m_pending,[](const Request& r) {
            auto reply=r.reply.lock();
            if (!reply) return true;
            std::lock_guard lock(reply->mutex);
            return reply->ticket != r.ticket;
        });
        // Stable priority order without temporary allocations in the tick.
        // With at most two admissions per tick, choose the best on demand below.
    }
    constexpr int max_snapshots_per_tick = 2;
    for (int n=0;n<max_snapshots_per_tick;++n) {
        Request request;
        {
            std::scoped_lock lock(m_submit_mutex,m_mutex);
            if (m_jobs.size() >= 6 || m_pending.empty()) break;
            const auto best=std::min_element(m_pending.begin(),m_pending.end(),[](const Request& a,const Request& b){return a.priority<b.priority;});
            request=std::move(*best);
            m_pending.erase(best);
        }
        if (request.reply.expired() || request.epoch != m_epoch.load()) continue;
        try {
            Job job = make_snapshot(request,world);
            if (job.snapshot.voxels.empty()) { publish_reply(request,{}); continue; }
            {
                std::lock_guard lock(m_mutex);
                if (request.epoch != m_epoch.load()) continue;
                m_jobs.emplace_back(std::move(job));
            }
            m_cv.notify_one();
        } catch (const std::bad_alloc&) {
            // Reject this optional navigation request rather than aborting the tick.
            publish_reply(request,{});
        }
    }
}

void System::publish_reply(const Request& request, Search_Result result) {
    // Epoch validation and publication share the same lock as clear().
    std::lock_guard lock(m_mutex);
    if (m_stop || request.epoch != m_epoch.load(std::memory_order_acquire)) return;
    auto reply = request.reply.lock();
    if (!reply) return;
    std::lock_guard reply_lock(reply->mutex);
    if (reply->ticket == request.ticket) {
        reply->result = std::move(result);
        reply->ready = true;
    }
}

void System::run() {
    for (;;) {
        Job job;
        {
            std::unique_lock lock(m_mutex);
            m_cv.wait(lock,[this] { return m_stop || !m_jobs.empty(); });
            if (m_stop) return;
            job = std::move(m_jobs.front());
            m_jobs.pop_front();
        }
        if (job.request.epoch != m_epoch.load(std::memory_order_acquire)) continue;
        if (job.request.reply.expired()) continue;
        Search_Result result;
        try { result = search(job.snapshot,job.from,job.goal,job.request.settings); }
        catch (const std::bad_alloc&) { /* optional route failed; agent can retry */ }
        publish_reply(job.request,std::move(result));
    }
}

bool System::passable(const Chunk_Manager& world, const glm::vec3& feet, float width, float height,
                      Travel travel, bool exact_snow) const {
    if (!valid_navigation_point(feet) || !valid_navigation_settings({width*.5f,height,travel,100})) return false;
    const float radius = width*0.5f;
    const int x0=static_cast<int>(std::floor(feet.x-radius+0.001f));
    const int x1=static_cast<int>(std::floor(feet.x+radius-0.001f));
    const int z0=static_cast<int>(std::floor(feet.z-radius+0.001f));
    const int z1=static_cast<int>(std::floor(feet.z+radius-0.001f));
    const int y0=static_cast<int>(std::floor(feet.y+0.001f));
    const int y1=static_cast<int>(std::floor(feet.y+height-0.001f));
    if (y0 < Config::world_min_y || y1 > Config::world_max_y) return false;
    constexpr int side=Config::chunk_size, section_height=Config::chunk_height;
    struct Entry {const Chunk* data=nullptr;int x=0,y=0,z=0;bool seen=false;};
    std::array<Entry,8> cache{};
    const auto read=[&](int x,int y,int z,bool support){
        if(y<Config::world_min_y||y>Config::world_max_y)return unknown_voxel;
        const int cx=section(x,side),cy=section(y,section_height),cz=section(z,side);
        auto& e=cache[(unsigned(cx)&1u)|((unsigned(cy)&1u)<<1u)|((unsigned(cz)&1u)<<2u)];
        if(!e.seen||e.x!=cx||e.y!=cy||e.z!=cz)e={world.get_chunk(cx,cy,cz),cx,cy,cz,true};
        if(!e.data)return unknown_voxel;
        const int lx=x-cx*side,ly=y-cy*section_height,lz=z-cz*side;
        const auto block=e.data->get_block(lx,ly,lz);
        if(support)return uint8_t(get_block_props(block).is_solid);
        if(exact_snow&&travel==Travel::Ground&&block==Snow_Layers::block){
            const float h=Snow_Layers::collision_height(e.data->get_meta(lx,ly,lz));
            if(Shallow_Contact::overlaps(y,feet.y,feet.y+height,h))return uint8_t(4u);
            if(h>0.f&&std::abs(feet.y-(float(y)+h+Shallow_Contact::epsilon))<.025f)
                return uint8_t(8u);
        }
        // Snapshot A* still treats a voxel as full; exact owner clearance
        // accepts the shallow foot volume without rewriting cached nav flags.
        if(travel==Travel::Ground&&y==y0&&(block==Block_Types::Soul_Sand||Shallow_Contact::low_soil(block))&&
           feet.y>=float(y)+Shallow_Contact::height(block,0)-Soul_Sand_Surface::epsilon)
            return uint8_t(8u); // resident shallow support, no body obstruction
        return nav_flags(block,get_block_props(block).shape==Block_Shape::Door &&
                              (e.data->get_meta(lx,ly,lz)&4u)!=0u);
    };
    bool shallow_support=false;
    for (int y=y0;y<=y1;++y)
        for (int z=z0;z<=z1;++z)
            for (int x=x0;x<=x1;++x){
                const auto flags=read(x,y,z,false);
                if(flags&5u)return false;
                shallow_support|=(flags&8u)!=0;
            }
    if (travel == Travel::Ground) {
        if(shallow_support)return true;
        for (int z=z0;z<=z1;++z) for (int x=x0;x<=x1;++x)
            if(read(x,y0-1,z,true)&1u)return true;
        return false;
    }
    return true;
}

float System::lod_delay(const glm::vec3& from, bool active) const {
    const float d2=horizontal_dist2(from,m_focus);
    if (d2 > 48.0f*48.0f) return active ? 2.8f : 6.0f;
    if (d2 > 28.0f*28.0f) return active ? 1.4f : 3.5f;
    return active ? 0.7f : 2.0f;
}

void Agent::reset() {
    m_route.clear(); m_next=0; m_refresh=0; m_stuck_timer=0; m_request_age=0;
    m_has_progress_anchor=false;
    m_waiting=false; m_ticket=0; m_had_result=false;
    // Late worker replies must not be able to resurrect an old route.
    std::lock_guard lock(m_reply->mutex);
    m_reply->ticket=0; m_reply->ready=false; m_reply->result={};
}

Steering Agent::steer(System& nav, const Chunk_Manager& world, float dt,
                      const glm::vec3& from, const glm::vec3& goal,
                      float width, float height, Travel mode, int priority) {
    Steering out;
    if (!valid_navigation_point(from) || !valid_navigation_point(goal) ||
        !valid_navigation_settings({width*.5f,height,mode,100})) { reset(); return out; }
    if (glm::length(goal-from) < 0.7f) { reset(); return out; }
    dt=std::clamp(dt,0.0f,0.25f);
    m_refresh-=dt;
    m_request_age+=dt;
    const bool goal_changed=horizontal_dist2(goal,m_goal) > 2.25f*2.25f ||
                            std::abs(goal.y-m_goal.y) > 1.4f;
    if (goal_changed) {
        m_route.clear(); m_next=0; m_refresh=0.0f; m_had_result=false;
        m_goal=goal;
        m_waiting=false;
        std::lock_guard lock(m_reply->mutex);
        m_reply->ticket=0; m_reply->ready=false;
    }
    if (m_waiting) {
        std::lock_guard lock(m_reply->mutex);
        if (m_reply->ready && m_reply->ticket == m_ticket) {
            m_route=std::move(m_reply->result.points);
            m_next=0;
            m_waiting=false;
            m_had_result=true;
            m_reply->ready=false;
            m_request_age=0;
            // Failed searches are not re-submitted every AI tick: avoid permanent
            // CPU load when the target is sealed behind unbreakable blocks.
            if (m_route.empty()) m_refresh=std::max(0.6f,nav.lod_delay(from,priority<=1));
        }
    }
    // Request disappeared (queue saturation / world reload): allow a retry.
    if (m_waiting && m_request_age > 3.5f) { m_waiting=false; m_refresh=0; m_route.clear(); }

    while (m_next < m_route.size()) {
        const glm::vec3 waypoint=feet_of(m_route[m_next]);
        if (horizontal_dist2(from,waypoint) < 0.18f*0.18f &&
            std::abs(waypoint.y-from.y) < 0.85f) ++m_next;
        else break;
    }
    if (m_next < m_route.size()) {
        const glm::vec3 waypoint=feet_of(m_route[m_next]);
        bool valid=nav.passable(world,waypoint,width,height,mode);
        // A route may contain compressed straight segments. Check swept clearance so
        // newly placed blocks halfway along a segment invalidate the path too.
        const glm::vec3 delta=waypoint-from;
        const float len=glm::length(delta);
        if (valid && len>1.0f) {
            const int segments=std::min(24,static_cast<int>(std::ceil(len/0.65f)));
            for (int i=1;i<segments && valid;++i) {
                glm::vec3 sample=from+delta*(static_cast<float>(i)/segments);
                // The grid waypoint is at integer support height. A level
                // leg starting in soul sand can cross its 1/8 lip.
                if(mode==Travel::Ground&&std::abs(delta.y)<.15f&&
                   Shallow_Contact::shallow_pose(from.y))
                    sample.y=std::round(sample.y);
                // During a 1-block jump the straight interpolation crosses the step;
                // the physical jump is allowed to arc above it, so only test level legs.
                if (mode==Travel::Ground && std::abs(delta.y)>0.5f) continue;
                valid=nav.passable(world,sample,width,height,mode);
            }
        }
        if (!valid) { m_route.clear(); m_next=0; m_refresh=0; m_had_result=false; }
    }
    if (m_next >= m_route.size() && !m_route.empty()) {
        m_route.clear(); m_next=0; m_refresh=0; // advance to the next local corridor
    }
    if (!m_waiting && m_route.empty() && m_refresh<=0.0f) {
        const Search_Settings cfg{width*0.5f,height,mode,mode == Travel::Flying ? 12000 : 8500};
        const uint64_t id = nav.submit(m_reply,from,goal,cfg,priority);
        if (id) {
            m_ticket=id; // submit() already registered the reply before publishing
            m_waiting=true;
            m_request_age=0.0f;
            m_refresh=nav.lod_delay(from,priority<=1);
        } else m_refresh=0.5f;
    }

    glm::vec3 waypoint=goal;
    if (m_next < m_route.size()) {
        waypoint=feet_of(m_route[m_next]);
        out.has_route=true;
    } else if (m_had_result && !m_waiting) {
        // No path from the current island: don't continuously push against a wall.
        return out;
    }
    glm::vec3 delta=waypoint-from;
    if (mode == Travel::Ground) delta.y=0.0f;
    const float len=glm::length(delta);
    if (len>0.01f) {
        out.direction=delta/len;
        // Approach a corner waypoint gently so a fast mob does not skip the
        // acceptance radius and oscillate around it at full running speed.
        if (out.has_route && len<0.6f) out.direction=out.direction*std::clamp(len*2.0f,0.15f,1.0f);
    }
    if (mode==Travel::Ground && out.has_route)
        out.jump=waypoint.y > from.y + 0.55f && horizontal_dist2(from,waypoint) < 2.25f;

    // Measure progress over an entire second, never per tick: slow animals
    // legitimately travel less than 0.12 blocks per 20 Hz AI update.
    if (!m_has_progress_anchor) {
        m_last_position=from;
        m_has_progress_anchor=true;
        m_stuck_timer=0.0f;
    }
    m_stuck_timer+=dt;
    if (m_stuck_timer >= 1.0f) {
        const float progressed=glm::length(from-m_last_position);
        if (progressed < 0.24f && glm::length(out.direction)>0.1f && !m_waiting) {
            m_route.clear(); m_next=0; m_refresh=0; m_had_result=false;
        }
        m_last_position=from;
        m_stuck_timer=0.0f;
    }
    return out;
}

} // namespace Mob_Nav
