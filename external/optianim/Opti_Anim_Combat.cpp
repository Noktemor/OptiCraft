#include "Opti_Anim_Combat.hpp"
#include <algorithm>
#include <cmath>
#include <map>

namespace oa {
bool Combat_Contact_Tracker::begin(uint64_t playback){
    if(playback==0||playback<m_latest)return false;
    if(playback==m_latest)return m_active;
    m_latest=playback;m_active=true;m_seen.clear();
    return true;
}

void Combat_Contact_Tracker::cancel(){m_active=false;m_seen.clear();}

Combat_Frame Combat_Contact_Tracker::resolve(const Animator& animator,float dt,
        std::span<const Combat_Probe> probes,std::span<const Combat_Target> targets){
    if(!m_active)return {Combat_Status::Inactive,{}};
    if(!(dt>0)||!std::isfinite(dt))return {Combat_Status::Invalid,{}};
    if(animator.window_budget_exceeded()||probes.size()>16||targets.size()>64)
        return {Combat_Status::Overflow,{}};

    std::map<Key,Combat_Contact> pending;
    std::size_t queries=0;
    for(const auto& window:animator.window_spans()){
        if(window.playback!=m_latest)continue;
        for(const auto& target:targets){
            Key key{window.revision,window.iteration,window.label,target.id};
            if(m_seen.contains(key))continue;
            for(std::size_t i=0;i<probes.size();++i){
                const auto& p=probes[i];
                if(!p.window_label.empty()&&p.window_label!=window.label)continue;
                if(++queries>max_sweeps_per_update)return {Combat_Status::Overflow,{}};
                auto hit=sweep_window(window,dt,p.trajectory,p.radius,target.volume);
                if(hit.status==Sweep_Status::Invalid)return {Combat_Status::Invalid,{}};
                if(hit.status!=Sweep_Status::Hit)continue;
                auto found=pending.find(key);
                if(found==pending.end()){
                    if(pending.size()+m_seen.size()>=max_remembered_hits)
                        return {Combat_Status::Overflow,{}};
                    pending.emplace(key,Combat_Contact{target.id,window,i,hit});
                }else if(hit.update_time<found->second.contact.update_time ||
                    (hit.update_time==found->second.contact.update_time&&i<found->second.probe)){
                    found->second={target.id,window,i,hit};
                }
            }
        }
    }
    // Запоминаем попадания только после проверки всего обновления.
    // Ошибка при проверке траектории не пометит цель уже поражённой.
    Combat_Frame out{Combat_Status::Ok,{}};
    out.hits.reserve(pending.size());
    for(auto& [key,value]:pending){m_seen.insert(key);out.hits.push_back(std::move(value));}
    std::stable_sort(out.hits.begin(),out.hits.end(),[](const auto& a,const auto& b){
        return a.contact.update_time<b.contact.update_time;
    });
    return out;
}
}
