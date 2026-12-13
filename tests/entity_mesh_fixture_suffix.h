static int ok=0,total=0;
void check(const char* name,bool result){++total;if(result)++ok;std::cout<<(result?"PASS ":"FAIL ")<<name<<'\n';}
void compare(const char* label,Dropped_Item_Manager& mgr){
    Chunk_Manager original,newer;
    std::vector<Chunk_Vertex> before,after;
    mgr.build_mesh_before(before,original);
    mgr.build_mesh(after,newer);
    const bool same=before.size()==after.size() &&
        (before.empty() || std::memcmp(before.data(),after.data(),before.size()*sizeof(Chunk_Vertex))==0);
    check(label,same);
    check("light sampled exactly once per visible item",original.light_calls==newer.light_calls);
}
int main(){
    Dropped_Item_Manager mgr;
    compare("empty world parity",mgr);
    mgr.m_time=.85f;mgr.m_collect_target={8,14,1};
    auto add=[&](Block_Types type,int count,glm::vec3 pos,float phase=0.f){
        Dropped_Item it;it.stack={type,count};it.position=pos;it.phase=phase;mgr.m_items.push_back(it);
    };
    add(Block_Types::Stone,1,{3,11,4});compare("single cube parity",mgr);
    add(Block_Types::Stone,8,{-1,0,-2},.8f);compare("double cube copy parity",mgr);
    add(Block_Types::Stone,33,{3.5f,1.5f,-3},1.7f);compare("triple cube copy parity",mgr);
    add(Block_Types::Flower,1,{4,2,6},.9f);compare("cross style sprite parity",mgr);
    add(Block_Types::Gem,64,{-7,15,3},.3f);compare("item sprite parity",mgr);
    add(Block_Types::Arrow,1,{11,22,33},.5f);
    mgr.m_items.back().thrown=true;mgr.m_items.back().velocity={3,6,-1};
    compare("oriented projectile parity",mgr);
    mgr.m_items.back().velocity={0,0,0};compare("stationary projectile parity",mgr);
    add(Block_Types::Book,1,{6,5,4},.1f);
    mgr.m_items.back().collecting=true;mgr.m_items.back().collect_time=.075f;
    mgr.m_items.back().collect_from={6,6,4};
    compare("collecting item parity",mgr);
    add(Block_Types::Air,0,{0,0,0});compare("empty slot parity",mgr);
    mgr.m_time=6.42f;mgr.m_collect_target={-3,32,19};
    compare("new spin phase and target parity",mgr);

    Chunk_Manager chunk;
    auto snap=mgr.capture_visual(chunk);
    const auto lighting_calls=chunk.light_calls;
    std::vector<Chunk_Vertex> held,after_mutation;
    Dropped_Item_Manager::build_visual_mesh(held,snap);
    mgr.m_items.clear();mgr.m_time=55.f;mgr.m_collect_target={0,0,0};chunk.bias=39;
    Dropped_Item_Manager::build_visual_mesh(after_mutation,snap);
    check("rendered geometry independent from changed simulation",held.size()==after_mutation.size()&&
        std::memcmp(held.data(),after_mutation.data(),held.size()*sizeof(Chunk_Vertex))==0);
    check("visual build performs zero additional chunk reads",chunk.light_calls==lighting_calls);
    check("no pointers to manager survive in visual data",snap.items.size()==7);
    // Use the production snapshot matcher and geometry function together.
    Dropped_Item_Manager moving;
    Dropped_Item it;it.stack={Block_Types::Stone,1};it.thrown=true;it.position={0,0,0};
    moving.m_items.push_back(std::move(it));
    using Ex=Game_Entity_Frame_Exchange<int,int,Dropped_Item_Manager::Visual_Snapshot>;
    Ex exchange;
    exchange.publish(1,{}, {},moving.capture_visual(chunk),{}, {},{},false,{},1,.05);
    moving.m_items[0].position={2,0,0};moving.m_time=.05f;
    exchange.publish(2,{}, {},moving.capture_visual(chunk),{}, {},{},false,{},1,.05);
    auto frame=exchange.acquire();
    auto mesh_at=[&](float a){std::vector<Chunk_Vertex> out;Dropped_Item_Manager::build_visual_mesh(out,frame->dropped_items,a);return out;};
    auto centroid=[](const auto& mesh){float sum=0;for(const auto& v:mesh)sum+=v.x;return sum/mesh.size();};
    auto start=mesh_at(0),middle=mesh_at(.5f),finish=mesh_at(1);
    check("actual item geometry interpolates x at start midpoint and finish",std::abs(centroid(start))<.0001f && std::abs(centroid(middle)-1)<.0001f && std::abs(centroid(finish)-2)<.0001f);
    std::vector<Chunk_Vertex> direct;moving.build_mesh(direct,chunk);
    check("finished pose byte-identical to noninterpolated item mesh",direct.size()==finish.size() && std::memcmp(direct.data(),finish.data(),finish.size()*sizeof(Chunk_Vertex))==0);
    std::cout<<"RESULT "<<ok<<'/'<<total<<'\n';
    return ok==total?0:1;
}
