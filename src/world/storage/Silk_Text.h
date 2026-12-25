#pragma once
#include "entities/player/Inventory.h"
#include "world/enchanting/Enchant_Catalog.h"
#include <iomanip>
#include <istream>
#include <ostream>

namespace Silk_Text {
inline bool horizontal_space(int ch){return ch==' '||ch=='\t';}
inline bool starts_suffix(int ch){return ch=='s'||ch=='b'||ch=='p'||ch=='f'||ch=='m'||ch=='d'||ch=='w'||ch=='e'||ch=='a'||ch=='l';}
inline void write_book_hex(std::ostream& out,const Item_Stack& s){
 constexpr char hex[]="0123456789abcdef";for(unsigned char c:*s.book){out.put(hex[c>>4]);out.put(hex[c&15]);}
}
inline bool read_book_hex(std::string_view h,Item_Stack& s){
 if(!is_player_book(s.type)||h.empty()||h.size()>2*Player_Book::max_bytes||h.size()%2)return false;
 auto nib=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;};
 std::string b;b.reserve(h.size()/2);for(size_t i=0;i<h.size();i+=2){int x=nib(h[i]),y=nib(h[i+1]);if(x<0||y<0)return false;b.push_back(char(x*16+y));}
 if(!Player_Book::valid(b,s.type==k_signed_book))return false;s.book=std::make_shared<const std::string>(std::move(b));return valid_book_payload(s);
}
inline void write_rank_rows(std::ostream& out,const Enchanting::Rank_List& ranks){
    out<<ranks.count;
    for(size_t i=0;i<ranks.count;++i)
        out<<' '<<unsigned(ranks.rows[i].id)<<' '<<unsigned(ranks.rows[i].rank);
}
inline bool line_end(int ch){return ch=='\r'||ch=='\n'||ch==std::char_traits<char>::eof();}
inline bool read_decimal(std::istream& in,unsigned& result){
    if(!horizontal_space(in.peek()))return false;
    while(horizontal_space(in.peek()))in.get();
    result=0;
    unsigned digits=0;
    for(int ch=in.peek();ch>='0'&&ch<='9';ch=in.peek()){
        if(digits++>=3)return false;
        result=result*10+unsigned(in.get()-'0');
    }
    return digits&&(horizontal_space(in.peek())||line_end(in.peek()));
}
inline bool read_anvil_work(std::istream& in,uint8_t& work){
    unsigned version,generation;
    if(!read_decimal(in,version)||version!=1||!read_decimal(in,generation)||
       generation==0||generation>max_anvil_work)return false;
    work=static_cast<uint8_t>(generation);
    return true;
}
inline void write_leather_color(std::ostream& out,uint32_t color){
    out<<"1 "<<((color>>16)&255u)<<' '<<((color>>8)&255u)<<' '<<(color&255u);
}
inline bool read_leather_color(std::istream& in,uint32_t& color){
    unsigned version,r,g,b;
    if(!read_decimal(in,version)||version!=1||!read_decimal(in,r)||!read_decimal(in,g)||
       !read_decimal(in,b)||r>255||g>255||b>255)return false;
    color=leather_color_flag|(r<<16)|(g<<8)|b;return true;
}
inline bool read_rank_rows(std::istream& in,Enchanting::Rank_List& rows){
    Enchanting::Rank_List next{};
    unsigned count;
    if(!read_decimal(in,count)||count==0||count>Enchanting::rank_capacity)return false;
    for(unsigned i=0;i<count;++i){
        unsigned id,rank;
        if(!read_decimal(in,id)||!read_decimal(in,rank)||id>255||rank==0||rank>255||
           (i&&id<=next.rows[i-1].id))return false;
        next.rows[i]={uint8_t(id),uint8_t(rank)};
    }
    next.count=count;rows=next;return true;
}
inline void write_suffix(std::ostream& out,const Item_Stack& stack){
    const auto ranks=Enchanting::rank_rows(stack);
    if(!ranks||!valid_anvil_work(stack)||!valid_leather_color(stack)){out.setstate(std::ios::failbit);return;}
    if(ranks->count){out<<" e2 ";write_rank_rows(out,*ranks);}
    if(stack.book){out<<" pages ";write_book_hex(out,stack);}
    if(stack.anvil_work)out<<" aw 1 "<<unsigned(stack.anvil_work);
    if(stack.leather_color){out<<" lc ";write_leather_color(out,stack.leather_color);}
}
// Only consume horizontal whitespace. Legacy dropped items are parsed in a
// stream of sequential records, so lookahead must never eat the next row.
inline bool read_suffix(std::istream& in,Item_Stack& dest){
    Item_Stack stack=dest;
    bool v2=false,work_seen=false,color_seen=false;
    const auto at_line_end=[](int ch){
        return ch=='\r'||ch=='\n'||ch==std::char_traits<char>::eof();
    };
    int order=0;
    for(;;){
        while(horizontal_space(in.peek()))in.get();
        if(at_line_end(in.peek()))break;
        std::string tag;
        if(!(in>>std::setw(10)>>tag))return false;
        if(color_seen)return false;
        if(tag=="lc"){
            if(stack.leather_color||!read_leather_color(in,stack.leather_color))return false;
            color_seen=true;continue;
        }
        if(work_seen)return false;
        if(tag=="aw"){
            if(stack.anvil_work||!read_anvil_work(in,stack.anvil_work))return false;
            work_seen=true;
            continue;
        }
        if(tag=="e2"){
            Enchanting::Rank_List ranks{};
            if(v2||order||Enchanting::has_rank_data(stack)||!read_rank_rows(in,ranks)||
               !Enchanting::restore_rank_rows(stack,{ranks.rows.data(),ranks.count}))return false;
            v2=true;
            continue;
        }
        if(v2&&tag!="pages")return false;
        const int next=tag=="silk"?1:tag=="breath"?2:tag=="frost"?3:tag=="mend"?4:
            tag=="depth"?5:tag=="bowforce"?6:tag=="watercall"?7:tag=="sweep"?8:tag=="pages"?9:0;
        if(next<=order)return false; // unknown, repeated, or out-of-order tag
        order=next;
        if(next==1){stack.enchant_silk_touch=1;continue;}
        if(!horizontal_space(in.peek()))return false;
        while(horizontal_space(in.peek()))in.get();
        if(at_line_end(in.peek()))return false;
        if(next==9){
            std::string hex;
            if(!(in>>std::setw(2*Player_Book::max_bytes+1)>>hex)||!read_book_hex(hex,stack))return false;
            continue;
        }
        const int value=in.get()-'0';
        const int max=(next==2||next==7||next==8)?3:next==3?2:next==6?5:1;
        if(value<1||value>max||(!horizontal_space(in.peek())&&!at_line_end(in.peek())))return false;
        switch(next){
            case 2: stack.enchant_deep_breath=value;break;
            case 3: stack.enchant_frost_step=value;break;
            case 4: stack.enchant_mending=value;break;
            case 5: stack.enchant_depth_grip=value;break;
            case 6: stack.enchant_bow_force=value;break;
            case 7: stack.enchant_water_call=value;break;
            case 8: stack.enchant_sweep=value;break;
            default:return false;
        }
    }
    if(!valid_book_payload(stack)||!valid_anvil_work(stack)||!valid_leather_color(stack)||!Enchanting::valid_registered_ranks(stack))return false;
    dest=std::move(stack);
    return true;
}
}
