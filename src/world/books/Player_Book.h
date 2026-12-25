#pragma once
#include "utils/text/Utf8.h"
#include <optional>
#include <cstdint>
#include <string_view>
#include <vector>
namespace Player_Book {
inline constexpr size_t max_pages=12,max_page_bytes=192,max_title_bytes=72,max_bytes=2+max_title_bytes+max_pages*(1+max_page_bytes);
inline constexpr uint8_t max_generation=2;
struct Contents{std::string title;std::vector<std::string> pages{1};uint8_t generation=0;};
inline constexpr uint8_t generation(std::string_view bytes) noexcept {
    return bytes.empty()?255u:uint8_t(static_cast<unsigned char>(bytes.front())>>4);
}
inline std::string_view title(std::string_view b) noexcept{
 if(b.size()<2)return {};size_t n=static_cast<unsigned char>(b[1]);return n<=max_title_bytes&&n<=b.size()-2?b.substr(2,n):std::string_view{};
}
inline bool valid_text(std::string_view t,bool page) noexcept{
 for(size_t i=0;i<t.size();){auto a=static_cast<unsigned char>(t[i++]);if((a>=32&&a<127)||(page&&a=='\n'))continue;
 if((a!=0xd0&&a!=0xd1)||i==t.size())return false;auto b=static_cast<unsigned char>(t[i++]);
 if((b&0xc0)!=0x80||!Utf8::is_supported_by_font(((a&31)<<6)|(b&63)))return false;}return true;
}
template<class F> inline bool scan(std::string_view raw,F&& f){
 if(raw.size()<3||raw.size()>max_bytes)return false;
 unsigned gen=generation(raw),n=static_cast<unsigned char>(raw.front())&15u;raw.remove_prefix(1);if(!n||n>max_pages||gen>max_generation)return false;
 for(unsigned i=0;i<=n;++i){if(raw.empty())return false;size_t len=static_cast<unsigned char>(raw.front());raw.remove_prefix(1);
 if(len>raw.size()||len>(i?max_page_bytes:max_title_bytes)||(!i&&gen&&!len))return false;
 auto v=raw.substr(0,len);raw.remove_prefix(len);if(!valid_text(v,i>0)||(!i&&!v.empty()&&v.find_first_not_of(' ')==std::string_view::npos))return false;f(i,v);}
 return raw.empty();
}
inline bool valid(std::string_view r,bool sealed) noexcept {return r.size()>1&&(r[1]!=0)==sealed&&scan(r,[](auto,auto){});}
inline std::optional<Contents> decode(std::string_view r){
 Contents c;c.generation=generation(r);c.pages.clear();if(!scan(r,[&](unsigned i,std::string_view s){if(i)c.pages.emplace_back(s);else c.title=s;}))return {};return c;
}
inline std::optional<std::string> encode(const Contents& c){
 if(c.pages.empty()||c.pages.size()>max_pages||c.title.size()>max_title_bytes||c.generation>max_generation||(!c.title.size()&&c.generation))return {};
 std::string r(1,char(c.pages.size()|(unsigned(c.generation)<<4)));auto field=[&](const auto& s){r.push_back(char(s.size()));r+=s;};field(c.title);
 for(const auto& s:c.pages){if(s.size()>max_page_bytes)return {};field(s);}if(!valid(r,!c.title.empty()))return {};return r;
}
// Preserve the complete immutable text. The high nibble previously had
// to be zero, so all original generation-zero books keep their exact bytes.
inline std::optional<std::string> copy(std::string_view raw) {
    if(!valid(raw,true)||generation(raw)>=max_generation)return {};
    std::string out(raw);
    out[0]=char(static_cast<unsigned char>(out[0])+16u);
    return out;
}
}
