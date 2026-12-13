static int passed=0,total=0;
void check(const char* name,bool ok){++total;if(ok)++passed;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';}
std::shared_ptr<FakeMob> mob(int id,glm::vec3 pos,int effect,bool invisible=false,bool dying=false,bool tame=false){
    auto o=std::make_shared<FakeMob>();o->draw_id=id;o->position=pos;o->status={effect,invisible};
    o->dying=dying;o->tamed=tame;return o;
}
int main(){
    Baseline_Mobs_Update baseline;
    auto aq=std::make_shared<AquaticCreature>();aq->model.draw_id=1;aq->chest_model.draw_id=2;
    aq->status={3,false};aq->position={10,3,10};aq->cargo=std::make_shared<Cargo>();aq->cargo->slots.resize(54);
    baseline.m_aquatic.push_back(aq);
    auto far_aq=std::make_shared<AquaticCreature>();far_aq->model.draw_id=4;
    far_aq->owned=true;far_aq->position={200,3,0};baseline.m_aquatic.push_back(far_aq);
    auto hidden_aq=std::make_shared<AquaticCreature>();hidden_aq->model.draw_id=5;
    hidden_aq->status={9,true};hidden_aq->position={11,0,4};baseline.m_aquatic.push_back(hidden_aq);
    baseline.m_bosses.push_back(mob(10,{2,0,1},10));
    baseline.m_knights.push_back(mob(11,{4,0,3},11));
    baseline.m_pigs.push_back(mob(20,{5,0,5},20));
    baseline.m_pigs.push_back(mob(21,{5,0,6},21,true));
    baseline.m_cows.push_back(mob(30,{6,0,4},30));
    baseline.m_sheep.push_back(mob(31,{7,0,4},0));
    baseline.m_chickens.push_back(mob(32,{8,0,4},32));
    baseline.m_horses.push_back(mob(40,{8,0,4},40,false,false,true));
    baseline.m_horses.push_back(mob(41,{200,0,4},41,false,false,true));
    baseline.m_horses.push_back(mob(42,{200,0,4},42,false,false,false));
    baseline.m_hostiles.push_back(mob(50,{1,0,1},50));
    Modern_Mobs_Update modern;
    static_cast<TestMobCollection&>(modern)=static_cast<const TestMobCollection&>(baseline);
    const Shader shader{};const glm::mat4 view{},projection{};
    std::vector<int> old_draws,new_draws;
    Effect_Particles before,after;
    active_draws=&old_draws;baseline.render(shader,view,projection,1.f,&before);
    active_draws=&new_draws;modern.render(shader,view,projection,1.f,&after,nullptr);
    check("mobs: same render order (including chest, bosses, hostiles)",old_draws==new_draws);
    check("mobs: same legacy particle events",before.entries==after.entries);
    check("mobs: invisible mob skipped",std::find(new_draws.begin(),new_draws.end(),21)==new_draws.end());
    check("mobs: far tamed horse skipped",std::find(new_draws.begin(),new_draws.end(),41)==new_draws.end());
    check("mobs: wild distant horse retained",std::find(new_draws.begin(),new_draws.end(),42)!=new_draws.end());
    check("mobs: far owned aquatic skipped",std::find(new_draws.begin(),new_draws.end(),4)==new_draws.end());
    check("mobs: aquatic chests retained",std::count(new_draws.begin(),new_draws.end(),2)==2);
    std::vector<Mob_Effect_Source> sources;
    new_draws.clear();active_draws=&new_draws;
    modern.render(shader,view,projection,1.f,nullptr,&sources);
    Effect_Particles replay;
    for(const auto& e:sources)replay.append(e.effects,e.feet,e.height,e.radius);
    check("mobs: snapshot draw traversal equals baseline",old_draws==new_draws);
    check("mobs: replay of snapshot effects equals baseline",before.entries==replay.entries);
    check("mobs: copied effect sources are non-empty",std::all_of(sources.begin(),sources.end(),[](const auto& s){return !s.effects.empty();}));
    check("mobs: snapshot contains all species effects",sources.size()>=8);

    Baseline_Village_System old_village;
    for(int i=0;i<4;++i){auto r=std::make_shared<Resident>();
        r->mob.draw_id=100+i;r->mob.position={float(i),0,0};r->effects={100+i,false};
        r->live=(i!=3);r->adult_flag=i%2==0;
        old_village.m_residents.push_back(r);
    }
    auto golem=std::make_shared<Golem>();golem->mob.draw_id=120;golem->effects={120,false};
    old_village.m_golems.push_back(golem);
    auto dead=std::make_shared<Golem>();dead->mob.draw_id=121;dead->health=0;
    old_village.m_golems.push_back(dead);
    Modern_Village_System new_village;
    static_cast<VillageCollection&>(new_village)=static_cast<const VillageCollection&>(old_village);
    Effect_Particles v_before,v_after;
    std::vector<int> vd_old,vd_new;
    active_draws=&vd_old;old_village.render(shader,view,projection,1.f,&v_before);
    active_draws=&vd_new;new_village.render(shader,view,projection,1.f,&v_after,nullptr);
    check("villages: residents and golems render same order",vd_old==vd_new);
    check("villages: same particle events",v_before.entries==v_after.entries);
    check("villages: dead residents and golems absent",std::find(vd_new.begin(),vd_new.end(),103)==vd_new.end()&&
        std::find(vd_new.begin(),vd_new.end(),121)==vd_new.end());
    std::vector<Mob_Effect_Source> v_sources;
    vd_new.clear();active_draws=&vd_new;
    new_village.render(shader,view,projection,1.f,nullptr,&v_sources);
    Effect_Particles v_replay;
    for(const auto& e:v_sources)v_replay.append(e.effects,e.feet,e.height,e.radius);
    check("villages: snapshot draw order unchanged",vd_new==vd_old);
    check("villages: snapshot effect replay matches baseline",v_replay.entries==v_before.entries);
    check("villages: no dead emitter captured",v_sources.size()==4);
    std::cout<<"DRAW_HASH_SEMANTICS mob="<<old_draws.size()<<" villages="<<vd_old.size()
             <<" particle="<<before.entries.size()+v_before.entries.size()<<'\n';
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';
    return passed==total?0:1;
}
