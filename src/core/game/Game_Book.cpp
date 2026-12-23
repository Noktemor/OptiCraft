#include "core/game/Game.h"
#include "world/logic/Lectern.h"
#include "utils/text/Localization.h"
#include "utils/logging/Logger.h"
#include <cstdlib>

void Game::use_lectern(glm::ivec3 pos,Block_Entity& entity){
    if(is_container_open()||m_spectator||!m_player_ptr->is_alive()||entity.slots.size()!=1)return;
    auto& stored=entity.slots.front();
    const bool insert=stored.is_empty();
    auto item=insert?m_inventory_ptr->get_hotbar_slot(size_t(m_inventory_ptr->get_selected_index())):stored;
    if(!is_player_book(item.type)||item.count!=1||!valid_book_payload(item))return;
    Game_Book_Session next;
    next.read_only=true;
    next.lectern=std::array<int,3>{pos.x,pos.y,pos.z};
    next.original=item;
    if(item.book){
        auto decoded=Player_Book::decode(*item.book);
        if(!decoded)return;
        next.contents=std::move(*decoded);
    }
    auto& world=*m_chunk_manager_ptr;
    const auto meta=world.get_block_meta_world(pos.x,pos.y,pos.z);
    const auto count=next.contents.pages.size();
    if(insert){
        const auto first=Lectern::state(meta,0,count,false);
        if(!m_inventory_ptr->use_selected_after_commit(item.type,[&]{
            if(meta!=first&&!world.set_block_meta_world(pos.x,pos.y,pos.z,first))return false;
            stored=std::move(item);
            return true;
        }))return;
    }else next.page=Lectern::page_for(meta,count);
    m_book_edit=std::move(next);
    m_block_interaction_ptr->cancel_actions();
    m_ui_actions.reset_session();m_gameplay_inputs.reset();
    publish_panel_state();
}

bool Game::open_book(){
    if(is_container_open()||m_inventory_panel_open||!m_player_ptr->is_alive()||m_spectator)return false;
    const auto selected=static_cast<size_t>(m_inventory_ptr->get_selected_index());
    const auto item=m_inventory_ptr->get_hotbar_slot(selected);
    if(!is_player_book(item.type)||item.count!=1||!valid_book_payload(item))return false;
    Game_Book_Session next;next.selected=selected;next.read_only=item.type==k_signed_book;next.original=item;
    if(item.book){
        auto decoded=Player_Book::decode(*item.book);
        if(!decoded)return false;
        next.contents=std::move(*decoded);
    }
    m_book_edit=std::move(next);
    m_block_interaction_ptr->cancel_actions();
    m_ui_actions.reset_session();m_gameplay_inputs.reset();
    publish_panel_state();
    return true;
}

bool Game::post_book_input(Simulation_Ui_Action_Inbox::Kind kind,char32_t cp,std::string text){
    const auto& panel=m_frame_input_targets.shown().panel;
    if(panel.kind!=Game_Panel_Frame::Kind::Book)return false;
    Simulation_Ui_Action_Inbox::Action a;a.kind=kind;a.codepoint=cp;
    if(!text.empty())a.book_text=std::make_shared<const std::string>(std::move(text));
    return m_ui_actions.post({panel.generation},std::move(a))==Simulation_Ui_Action_Inbox::Post_Result::Accepted;
}

bool Game::handle_book_input(){
    if(m_frame_input_targets.shown().panel.kind!=Game_Panel_Frame::Kind::Book)return false;
    using K=Simulation_Ui_Action_Inbox::Kind;
    auto pressed=[&](int key){return m_input_ptr->is_key_pressed(key);};
    const bool ctrl=m_input_ptr->is_key_held(GLFW_KEY_LEFT_CONTROL)||m_input_ptr->is_key_held(GLFW_KEY_RIGHT_CONTROL);
    if(pressed(GLFW_KEY_ESCAPE))post_book_input(K::Book_Escape);
    else if(pressed(GLFW_KEY_PAGE_UP))post_book_input(K::Book_Prev);
    else if(pressed(GLFW_KEY_PAGE_DOWN))post_book_input(K::Book_Next);
    else if(pressed(GLFW_KEY_UP))post_book_input(K::Book_Up);
    else if(pressed(GLFW_KEY_DOWN))post_book_input(K::Book_Down);
    else if(pressed(GLFW_KEY_BACKSPACE))post_book_input(K::Book_Backspace);
    else if(pressed(GLFW_KEY_ENTER)||pressed(GLFW_KEY_KP_ENTER))post_book_input(ctrl?K::Book_Sign:K::Book_Enter);
    else if(ctrl&&pressed(GLFW_KEY_S))post_book_input(K::Book_Save);
    else if(ctrl&&pressed(GLFW_KEY_V)){
        // Only on a paste gesture; bound the copied bytes. Neither links
        // nor strings beginning with '/' receive special interpretation.
        if(const char* raw=glfwGetClipboardString(m_window_ptr->get_glfw_ptr())){
            size_t n=0;while(n<1024&&raw[n])++n;
            post_book_input(K::Book_Paste,0,std::string(raw,n));
        }
    }
    return true;
}

void Game::apply_book_input(const Simulation_Ui_Action_Inbox::Action& a){
    if(!m_book_edit)return;
    auto& b=*m_book_edit;
    const auto selected=static_cast<size_t>(m_inventory_ptr->get_selected_index());
    auto* slot=m_inventory_ptr->get_panel_slot_mutable(Inventory::k_panel_hotbar_start+selected);
    using K=Simulation_Ui_Action_Inbox::Kind;
    if(b.lectern){
        const auto [x,y,z]=*b.lectern;
        auto& world=*m_chunk_manager_ptr;
        const auto delta=m_player_ptr->get_position()-(glm::vec3(x,y,z)+glm::vec3(.5f));
        auto* e=world.get_block_entity(x,y,z);
        if(!m_player_ptr->is_alive()||m_spectator||glm::dot(delta,delta)>49.f||
           world.get_block_world(x,y,z)!=Block_Types::Lectern||!e||e->type!=Block_Entity_Type::Lectern||
           e->slots.size()!=1||!b.matches(b.selected,e->slots.front())){close_container();return;}
        const auto meta=world.get_block_meta_world(x,y,z);
        if(a.kind==K::Book_Save){
            if(!m_inventory_ptr->try_add_stack_exact(e->slots.front()))return;
            e->slots.front()={};
            world.set_block_meta_world(x,y,z,uint8_t(meta&3u));
            close_container();return;
        }
        if(a.kind==K::Book_Escape){close_container();return;}
        if(a.kind==K::Book_Prev||a.kind==K::Book_Next){
            const auto old=b.page;
            b.step(a.kind==K::Book_Prev);
            if(old!=b.page&&!world.set_block_meta_world(x,y,z,Lectern::state(meta,b.page,b.contents.pages.size(),true)))b.page=old;
        }
        if(a.kind==K::Book_Up&&b.scroll>0)--b.scroll;
        if(a.kind==K::Book_Down&&b.scroll<b.max_scroll())++b.scroll;
        return;
    }
    if(!slot||!b.matches(selected,*slot)||!m_player_ptr->is_alive()||m_spectator){
        close_container();push_chat_message(tr("book.save_failed"),true);return;
    }
    if(a.kind==K::Book_Escape){
        if(b.signing){b.signing=false;b.contents.title.clear();m_ui_actions.reset_session();}
        else close_container();
        return;
    }
    if(!b.signing){
        if(a.kind==K::Book_Prev)b.step(true);
        if(a.kind==K::Book_Next)b.step(false);
        if(a.kind==K::Book_Up&&b.scroll>0)--b.scroll;
        if(a.kind==K::Book_Down&&b.scroll<b.max_scroll())++b.scroll;
    }
    if(b.read_only)return;
    if((!b.signing&&a.kind==K::Book_Save)||(b.signing&&a.kind==K::Book_Enter)){
        const bool sealed=b.signing;
        if(!b.commit(*slot,selected,sealed)){
            push_chat_message(tr(sealed?"book.title_required":"book.save_failed"),true);return;
        }
        close_container();
        try{
            if(std::getenv("OPTICRAFT_CMDFILE"))LOG_INFO(sealed?"[Book] Signed":"[Book] Draft saved");
            push_chat_message(tr(sealed?"book.signed_done":"book.saved"));
        }catch(...){}
        return;
    }
    if(a.kind==K::Book_Sign&&!b.signing){b.signing=true;m_ui_actions.reset_session();}
    else if(a.kind==K::Book_Character||a.kind==K::Book_Paste||a.kind==K::Book_Backspace||a.kind==K::Book_Enter){
        if(a.kind==K::Book_Character)b.append(a.codepoint);
        else if(a.kind==K::Book_Paste&&a.book_text)b.paste(*a.book_text);
        else if(a.kind==K::Book_Backspace)b.backspace();
        else if(a.kind==K::Book_Enter)b.append('\n');
        if(!b.signing)b.scroll=b.max_scroll();
    }
}

void Game::capture_book_panel(Game_Panel_Frame& panel) const{
    const auto& b=*m_book_edit;
    panel.title=b.signing?tr("book.sign"):b.read_only?tr("book.signed"):tr("book.draft");
    panel.layout.size={300.f,178.f};panel.layout.book_paper=true;panel.layout.book_sealed=b.read_only;
    auto line=[&](std::string s,float y){panel.layout.labels.push_back({std::move(s),{14.f,y}});};
    if(b.signing){
        line(tr("book.sign_hint"),35.f);line(b.contents.title+"_",67.f);line(tr("book.sign_hint2"),145.f);return;
    }
    auto page=tr("book.page",{std::to_string(b.page+1),std::to_string(b.contents.pages.size())});
    if(b.read_only){
        auto title=Utf8::prefix(b.contents.title,Game_Book_Session::title_columns);
        if(title.size()!=b.contents.title.size())title+="...";
        line(std::move(title),25.f);
    }else line(page,25.f);
    auto rows=b.rows();if(!b.read_only)rows.back()+="_";
    const auto end=std::min(rows.size(),b.scroll+Game_Book_Session::visible_rows);
    for(size_t i=b.scroll;i<end;++i)line(std::move(rows[i]),42.f+float(i-b.scroll)*12.f);
    if(b.read_only){line(std::move(page),139.f);line(tr(b.lectern?"book.lectern_hint":"book.read_hint"),153.f);}
    else{line(tr("book.edit_hint"),141.f);line(tr("book.edit_hint2"),154.f);}
}
