void Baseline_Mobs_Update::render(const Shader& shader, const glm::mat4& view, const glm::mat4& projection, float ambient, Effect_Particles* particles) const {
    auto nearby=[&](glm::vec3 p){const auto q=glm::vec3(view*glm::vec4(p,1.f));return glm::dot(q,q)<=96.f*96.f;};
    for(const auto& a:m_aquatic) if(!a->is_dying()&&(!a->owned||nearby(a->position))){
        if(particles){const auto& st=Aquatic::get(a->kind);const float scale=a->pet.baby?.6f:1.f;particles->append(a->effects(),a->position,st.height*scale,st.radius*scale+.12f);}
        if(!a->effects().has(Status_Effect::Invisibility))a->model.render(shader,view,projection,ambient);
        if(a->cargo)for(size_t i=0;i<a->cargo->slots.size()/27;++i){
            const float yaw=glm::radians(a->yaw),x=(float(i)-float(a->cargo->slots.size()/27-1)*.5f)*.88f,z=-.88f;
            a->chest_model.set_position(a->position+glm::vec3(x*std::cos(yaw)+z*std::sin(yaw),3.0f,-x*std::sin(yaw)+z*std::cos(yaw)));
            a->chest_model.set_yaw_degrees(a->yaw);
            a->chest_model.render(shader,view,projection,ambient);
        }
    }
    for (const auto& boss : m_bosses) {
        if(particles&&!boss->is_dying()&&!boss->effects().empty()){glm::vec3 lo,hi;boss->compute_hitbox(lo,hi);particles->append(boss->effects(),boss->get_position(),hi.y-lo.y,(hi.x-lo.x)*.5f+.12f);}
        boss->render(shader, view, projection, ambient);
    }
    for (const auto& knight : m_knights) {
        if(particles&&!knight->is_dying())particles->append(knight->effects(),knight->get_position(),3.18f,1.25f);
        if(!knight->effects().has(Status_Effect::Invisibility))knight->render(shader, view, projection, ambient);
    }
    auto emit=[&](const auto& mob){if(particles&&!mob->is_dying()&&!mob->effects().empty()){const auto lo=mob->get_hitbox_min(),hi=mob->get_hitbox_max();particles->append(mob->effects(),mob->get_position(),hi.y-lo.y,std::max(hi.x-lo.x,hi.z-lo.z)*.5f+.12f);}};
    for (const auto& pig : m_pigs) {
        emit(pig);
        if(!pig->effects().has(Status_Effect::Invisibility))pig->render(shader, view, projection, ambient);
    }
    for (const auto& cow : m_cows) {
        emit(cow);
        if(!cow->effects().has(Status_Effect::Invisibility))cow->render(shader, view, projection, ambient);
    }
    for (const auto& sheep : m_sheep) {
        emit(sheep);
        if(!sheep->effects().has(Status_Effect::Invisibility))sheep->render(shader, view, projection, ambient);
    }
    for (const auto& chicken : m_chickens){emit(chicken);if(!chicken->effects().has(Status_Effect::Invisibility))chicken->render(shader,view,projection,ambient);}
    for (const auto& horse : m_horses) {
        if(horse->is_tamed()&&!nearby(horse->get_position()))continue;
        emit(horse);
        if(!horse->effects().has(Status_Effect::Invisibility))horse->render(shader, view, projection, ambient);
    }
    for (const auto& hostile : m_hostiles) {
        emit(hostile);
        if(!hostile->effects().has(Status_Effect::Invisibility))hostile->render(shader, view, projection, ambient);
    }
}
