#pragma once
#include "core/game/Game_Ui_Frame.h"
#include <mutex>
#include <string>
#include <vector>

// Chat editor/history belong to frontend; log producers may run on either
// owner. Only copied presentation data cross the boundary, never references.
class Chat_Presentation_Exchange final {
public:
    static constexpr std::size_t log_capacity=100;
    static constexpr float line_seconds=10.f;
    void push(const std::string& text,bool error=false) {
        std::lock_guard lock(m_mutex);
        std::size_t start=0;
        while(start<=text.size()) {
            auto end=text.find('\n',start);
            if(end==std::string::npos)end=text.size();
            if(end>start){
                m_log.push_back({text.substr(start,end-start),error,line_seconds});
                if(m_log.size()>log_capacity)m_log.erase(m_log.begin());
            }
            if(end==text.size())break;
            start=end+1;
        }
    }
    void update_frontend(float dt,bool open,const std::string& draft) {
        std::lock_guard lock(m_mutex);
        for(auto& line:m_log)line.time_left=std::max(0.f,line.time_left-dt);
        if(open)m_draft=draft;else m_draft.clear();
        m_open=open;
    }
    [[nodiscard]] std::optional<Game_Chat_Frame> capture() const {
        std::lock_guard lock(m_mutex);
        if(!m_open && std::none_of(m_log.begin(),m_log.end(),[](const auto& line){return line.time_left>0.f;}))return std::nullopt;
        Game_Chat_Frame frame;frame.capture(m_log,m_draft,m_open);return frame;
    }
    void clear_log(){std::lock_guard lock(m_mutex);m_log.clear();}
    void reset(){std::lock_guard lock(m_mutex);m_log.clear();m_draft.clear();m_open=false;}
private:
    mutable std::mutex m_mutex;
    std::vector<Hud_Chat_Line> m_log;
    std::string m_draft;
    bool m_open=false;
};
