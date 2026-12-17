#include "core/game/Game_Chat.h"

#include <cassert>
#include <string>

int main() {
    Game_Chat chat;
    assert(!chat.capture());
    chat.open(true);
    chat.append(U'я');
    chat.append(U'б');
    chat.update(0.f, true, true);
    auto draft = chat.capture();
    assert(draft && draft->open && draft->input == "/я");
    chat.update(0.39f, false, true);
    assert(chat.text() == "/я");
    chat.update(0.02f, false, true);
    assert(chat.text() == "/");
    chat.set_draft("/time");
    assert(chat.submit() == "/time" && !chat.is_open());
    assert(!chat.capture());

    chat.open(false);
    chat.append(U'ж');
    chat.history_prev();
    assert(chat.text() == "/time");
    chat.history_next();
    assert(chat.text() == "ж");
    chat.autocomplete({"/time set", "/time add"});
    assert(chat.text() == "/time ");
    auto suggestions = chat.capture();
    assert(suggestions && suggestions->lines.size() == 1);
    assert(suggestions->lines.front().text == "set  add");
    chat.autocomplete({"/time set"});
    assert(chat.text() == "/time set ");
    assert(chat.close());
    assert(!chat.close());
    chat.update(11.f, false, false);
    assert(!chat.capture());

    chat.open(false);
    for (int i = 0; i < 105; ++i) chat.append(U'о');
    assert(chat.text().size() == 200); // Кириллица занимает два байта, лимит считается в символах.
    assert(chat.submit().size() == 200);
    chat.push("ошибка", true);
    auto before = chat.capture();
    chat.reset();
    assert(!chat.is_open() && !chat.capture());
    assert(before && before->lines.front().is_error); // Опубликованный снимок не мутирует.
    chat.open(false);
    chat.history_prev();
    assert(chat.text().size() == 200);
}
