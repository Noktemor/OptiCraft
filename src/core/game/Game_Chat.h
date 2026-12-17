#ifndef OPTICRAFT_GAME_CHAT_H
#define OPTICRAFT_GAME_CHAT_H

#include "core/game/Chat_Presentation_Exchange.h"

#include <string>
#include <vector>

class Game_Chat {
public:
    void open(bool with_slash);
    bool close();
    bool is_open() const noexcept { return m_chat_open; }
    void reset();
    void clear_log() { m_chat_presentation.clear_log(); }
    auto capture() { return m_chat_presentation.capture(); }
    void push(const std::string& text, bool is_error = false) { m_chat_presentation.push(text, is_error); }
    void append(char32_t codepoint);
    void set_draft(std::string draft);
    void update(float delta_time, bool backspace_pressed, bool backspace_held);
    std::string submit();
    void history_prev();
    void history_next();
    const std::string& text() const noexcept { return m_chat_input; }
    void autocomplete(const std::vector<std::string>& options);

private:
    static constexpr size_t k_chat_input_max = 100;
    bool m_chat_open{false};
    std::string m_chat_input;
    std::vector<std::string> m_chat_history;   // отправленные строки для стрелок вверх/вниз
    int m_chat_history_index{-1};
    std::string m_chat_history_draft;          // то, что печаталось до входа в историю
    Chat_Presentation_Exchange m_chat_presentation;
    float m_backspace_timer{0.0f};
};
#endif
