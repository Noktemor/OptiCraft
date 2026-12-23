#pragma once
#include "entities/player/Inventory.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "world/books/Player_Book.h"
#include <algorithm>
#include <optional>
#include <array>
#include <string_view>

// A session edits a private copy. A commit replaces metadata in exactly one
// still-selected slot, never spawning or moving any inventory item.
struct Game_Book_Session {
    static constexpr size_t columns=31, visible_rows=8, title_columns=30;
    size_t selected=0, page=0, scroll=0;
    bool signing=false, read_only=false;
    std::optional<std::array<int,3>> lectern;
    Item_Stack original;
    Player_Book::Contents contents;
    bool matches(size_t current,const Item_Stack& stack) const noexcept {
        return current==selected&&stack.count==original.count&&stack.book==original.book&&
            Item_Stack_Transfer::same(stack,original);
    }
    std::vector<std::string> rows() const {
        std::vector<std::string> out(1);
        size_t column=0;const auto& text=contents.pages[page];
        for(size_t i=0;i<text.size();){
            const size_t start=i;const auto cp=Utf8::next(text,i);
            if(cp=='\n'||column==columns){out.emplace_back();column=0;}
            if(cp!='\n'){out.back().append(text,start,i-start);++column;}
        }
        return out;
    }
    size_t max_scroll() const {const size_t n=rows().size();return n>visible_rows?n-visible_rows:0;}
    void step(bool prev) {
        if(prev){if(page>0)--page;}
        else if(page+1<contents.pages.size())++page;
        else if(!read_only&&contents.pages.size()<Player_Book::max_pages){contents.pages.emplace_back();++page;}
        scroll=0;
    }
    bool append(char32_t cp) {
        if(read_only||(!Utf8::is_supported_by_font(cp)&&(cp!='\n'||signing)))return false;
        auto& text=signing?contents.title:contents.pages[page];
        if(signing&&Utf8::length(text)>=title_columns)return false;
        std::string glyph;Utf8::append(glyph,cp);
        if(text.size()+glyph.size()>(signing?Player_Book::max_title_bytes:Player_Book::max_page_bytes))return false;
        text+=glyph;return true;
    }
    void backspace(){if(!read_only)Utf8::pop_back(signing?contents.title:contents.pages[page]);}
    void paste(const std::string& s){
        if(read_only)return;
        for(size_t i=0;i<s.size();){
            const size_t start=i;const auto cp=Utf8::next(s,i);
            if(i-start!=(cp<128?1:2))continue;
            if(cp=='\r'){if(i<s.size()&&s[i]=='\n')++i;append('\n');}
            else if(cp=='\n'||Utf8::is_supported_by_font(cp))append(cp);
        }
    }
    bool commit(Item_Stack& stack,size_t current,bool seal) const {
        if(read_only||!matches(current,stack)||stack.type!=k_draft_book)return false;
        auto prepared=contents;
        if(seal){
            const auto first=prepared.title.find_first_not_of(' ');
            if(first==std::string::npos)return false;
            prepared.title=prepared.title.substr(first,prepared.title.find_last_not_of(' ')-first+1);
        }else prepared.title.clear();
        auto bytes=Player_Book::encode(prepared);
        if(!bytes)return false;
        auto payload=std::make_shared<const std::string>(std::move(*bytes));
        stack.book=std::move(payload);
        if(seal)stack.type=k_signed_book;
        return true;
    }
};
