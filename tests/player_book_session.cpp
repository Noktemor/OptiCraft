#include "core/game/Game_Book.h"
#include <cassert>
#include <iostream>
int main(){
    Item_Stack d{k_draft_book,1};
    {
        Game_Book_Session b;b.original=d;b.selected=2;
        assert(!b.contents.pages.empty());
        b.paste("Ёжик\r\n/join example.org");
        assert(b.contents.pages[0]=="Ёжик\n/join example.org");
        b.step(false);b.step(false);b.step(true);
        assert(b.page==1 && b.contents.pages.size()==3 && b.contents.pages[1].empty());
        assert(b.append(U'Я'));b.backspace();assert(b.contents.pages[1].empty());
        b.append(U'З');
        for(int i=0;i<500;++i)b.append(U'Я');
        assert(b.contents.pages[1].size()==192);
        // Same untouched item in another slot is not our editor's item.
        assert(!b.commit(d,5,false)&&!d.book);
        assert(b.commit(d,2,false)&&d.book&&d.type==k_draft_book);
    }
    auto contents=Player_Book::decode(*d.book);assert(contents&&contents->pages.size()==3);
    auto snapshot=d.book;
    {
        Game_Book_Session b;b.original=d;b.contents=*contents;
        b.append(U'а');b.signing=true;b.append(U' ');assert(!b.commit(d,0,true));
        assert(d.type==k_draft_book&&d.book==snapshot);
        // Cancel editing: all changes belonged to the session copy.
    }
    assert(d.book==snapshot);
    {
        Game_Book_Session b;b.original=d;b.signing=true;b.contents=*contents;
        b.paste("  Первый рассказ  ");
        assert(b.commit(d,0,true)&&d.type==k_signed_book&&d.count==1);
        assert(Player_Book::title(*d.book)=="Первый рассказ");
        assert(Player_Book::decode(*d.book)->pages==contents->pages);
    }
    Game_Book_Session r;r.original=d;r.contents=*Player_Book::decode(*d.book);r.read_only=true;
    r.step(false);r.step(false);r.step(false);
    assert(r.page==2 && r.contents.pages.size()==3);
    assert(!r.append(U'A'));r.backspace();r.paste("Edit arm");
    assert(!r.commit(d,0,false)&&r.contents.pages==contents->pages);
    std::cout<<"PASS: UTF-8, blank pages, size cap, stale slot ownership, cancel, save, sign and read-only.\n";
}
