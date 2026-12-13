#pragma once
#include "input/Simulation_Ui_Action_Inbox.h"
#include "utils/text/Utf8.h"
#include <string>
#include <utility>

// Единственный владелец — симуляция. Ни GLFW, ни указателей на поле ввода.
class Anvil_Name_Input final {
public:
    using Kind=Simulation_Ui_Action_Inbox::Kind;
    using Action=Simulation_Ui_Action_Inbox::Action;
    static constexpr std::size_t max_characters=24;
    [[nodiscard]] bool editing(std::uint64_t generation) const noexcept {
        return m_editing && m_generation==generation;
    }
    [[nodiscard]] const std::string& draft() const noexcept {return m_draft;}
    void cancel() noexcept {m_editing=false; m_draft.clear();}
    // Commit is invoked before closing: an exception leaves the draft intact.
    template<class Initial,class Commit>
    void apply(const Action& action,std::uint64_t current,bool target_valid,
               Initial&& initial,Commit&& commit) {
        if(action.generation!=current || !Simulation_Ui_Action_Inbox::is_anvil_text(action.kind)) return;
        if(!target_valid){cancel();return;}
        if(action.kind==Kind::Anvil_Begin){
            if(!editing(current)){
                auto value=Utf8::prefix(initial(),max_characters);
                m_draft=std::move(value);m_generation=current;m_editing=true;
            }
            return;
        }
        if(!editing(current))return;
        switch(action.kind){
        case Kind::Anvil_Character:
            if(Utf8::is_supported_by_font(action.codepoint) && Utf8::length(m_draft)<max_characters)
                Utf8::append(m_draft,action.codepoint);
            break;
        case Kind::Anvil_Backspace: Utf8::pop_back(m_draft);break;
        case Kind::Anvil_Commit: commit(m_draft);cancel();break;
        case Kind::Anvil_Cancel: cancel();break;
        default:break;
        }
    }
private:
    std::string m_draft;
    std::uint64_t m_generation=0;
    bool m_editing=false;
};
