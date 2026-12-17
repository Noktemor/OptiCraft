#include "core/game/Game_Chat.h"

#include "utils/text/Utf8.h"
#include <utility>

void Game_Chat::open(bool with_slash) {
    m_chat_open = true;
    m_chat_input = with_slash ? "/" : "";
    m_chat_history_index = -1;
    m_chat_history_draft.clear();
    m_backspace_timer = 0.0f;
    m_chat_presentation.update_frontend(0.f,true,m_chat_input);
}

bool Game_Chat::close() {
    if (!m_chat_open) return false;
    m_chat_open = false;
    m_chat_input.clear();
    m_chat_history_index = -1;
    m_chat_presentation.update_frontend(0.f,false,m_chat_input);
    return true;
}

// Сброс кадра и лога мира не стирает историю отправленных строк.
void Game_Chat::reset() {
    m_chat_open = false;
    m_chat_input.clear();
    m_chat_presentation.reset();
}

void Game_Chat::append(char32_t codepoint) {
    if (!m_chat_open || Utf8::length(m_chat_input) >= k_chat_input_max) return;
    Utf8::append(m_chat_input, codepoint);
    m_chat_history_index = -1;
}

void Game_Chat::set_draft(std::string draft) {
    m_chat_input = std::move(draft);
    m_chat_presentation.update_frontend(0.f, true, m_chat_input);
}

void Game_Chat::update(float delta_time, bool backspace_pressed, bool backspace_held) {
    if (!m_chat_open) {m_chat_presentation.update_frontend(delta_time,false,m_chat_input);return;}

    // Backspace: сразу по нажатию, потом автоповтор при удержании.
    if (backspace_pressed) {
        Utf8::pop_back(m_chat_input);
        m_backspace_timer = 0.4f;
    } else if (backspace_held) {
        m_backspace_timer -= delta_time;
        if (m_backspace_timer <= 0.0f) {
            Utf8::pop_back(m_chat_input);
            m_backspace_timer = 0.04f;
        }
    }
    m_chat_presentation.update_frontend(delta_time,true,m_chat_input);
}

std::string Game_Chat::submit() {
    const std::string line = m_chat_input;
    close();
    if (line.empty()) return {};

    if (m_chat_history.empty() || m_chat_history.back() != line) {
        m_chat_history.push_back(line);
        if (m_chat_history.size() > 50) m_chat_history.erase(m_chat_history.begin());
    }
    return line;
}

void Game_Chat::history_prev() {
    if (m_chat_history.empty()) return;
    if (m_chat_history_index < 0) {
        m_chat_history_draft = m_chat_input;
        m_chat_history_index = static_cast<int>(m_chat_history.size()) - 1;
    } else if (m_chat_history_index > 0) {
        --m_chat_history_index;
    }
    m_chat_input = m_chat_history[static_cast<size_t>(m_chat_history_index)];
}

void Game_Chat::history_next() {
    if (m_chat_history_index < 0) return;
    if (++m_chat_history_index >= static_cast<int>(m_chat_history.size())) {
        m_chat_history_index = -1;
        m_chat_input = m_chat_history_draft;
    } else {
        m_chat_input = m_chat_history[static_cast<size_t>(m_chat_history_index)];
    }
}

void Game_Chat::autocomplete(const std::vector<std::string>& options) {
    if (options.empty()) return;

    if (options.size() == 1) {
        m_chat_input = options[0] + " ";
        return;
    }

    // Несколько вариантов: дописываем общий префикс, а сами варианты показываем в чате.
    std::string common = options[0];
    for (const std::string& option : options) {
        size_t n = 0;
        while (n < common.size() && n < option.size() && common[n] == option[n]) ++n;
        common.resize(n);
    }
    if (common.size() > m_chat_input.size()) m_chat_input = common;

    const size_t last_space = options[0].find_last_of(' ');
    std::string list;
    for (const std::string& option : options) {
        if (!list.empty()) list += "  ";
        list += option.substr(last_space == std::string::npos ? 0 : last_space + 1);
    }
    push(list);
}
