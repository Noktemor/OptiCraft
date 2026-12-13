#pragma once
#include "world/crafting/Recipe.h"
#include "world/crafting/Smelting.h"
#include <algorithm>
#include <string_view>

namespace Recipe_Book {
struct Card {
    std::string name,search;
    const Recipe* craft=nullptr;
    const Smelting_Recipe* heat=nullptr;
};

inline std::string normalized(std::string_view source){
    std::string out;out.reserve(source.size());
    bool space=true;
    for(unsigned char c:source){
        if(c=='_'||c=='-'||c==' '||c=='\t'){
            if(!space)out+=' ';
            space=true;continue;
        }
        if(c>='A'&&c<='Z')c=static_cast<unsigned char>(c-'A'+'a');
        out+=static_cast<char>(c);space=false;
    }
    if(!out.empty()&&out.back()==' ')out.pop_back();
    return out;
}
inline std::vector<Card> cards(){
    const auto& recipes=Recipe_Registry::get_instance();
    const auto& furnace=Smelting_Registry::get_instance();
    std::vector<Card> result;
    result.reserve(recipes.entries().size()+furnace.entries().size());
    for(const auto& r:recipes.entries()){
        const auto& name=get_block_props(r.output_type).name;
        result.push_back({name,normalized(name+" "+r.name),&r,nullptr});
    }
    for(const auto& [_,r]:furnace.entries()){
        const auto& name=get_block_props(r.output).name;
        const auto& in=get_block_props(r.input).name;
        result.push_back({name,normalized(name+" "+in),nullptr,&r});
    }
    std::sort(result.begin(),result.end(),[](const Card& a,const Card& b){
        // Different recipes for the same result are distinct and stable.
        if(a.name!=b.name)return a.name<b.name;
        if(bool(a.craft)!=bool(b.craft))return bool(a.craft);
        return a.craft?a.craft->name<b.craft->name:a.heat->input<b.heat->input;
    });
    return result;
}
inline std::vector<std::size_t> filter(const std::vector<Card>& cards,std::string_view query){
    const auto needle=normalized(query);
    std::vector<std::size_t> result;result.reserve(cards.size());
    for(std::size_t i=0;i<cards.size();++i)
        if(needle.empty()||cards[i].search.find(needle)!=std::string::npos)result.push_back(i);
    return result;
}
struct Ingredient {Block_Types item=Block_Types::Air;int tag=-1;};
inline std::array<Ingredient,9> pattern(const Recipe& r){
    std::array<Ingredient,9> result{};
    if(!r.shapeless){
        for(int y=0;y<r.shaped_height;++y)for(int x=0;x<r.shaped_width;++x){
            const int i=y*r.shaped_width+x;
            result[y*3+x]={r.shaped_grid[i],r.shaped_tags[i]};
        }
        return result;
    }
    std::size_t i=0;
    for(const auto& [item,n]:r.ingredients)for(int j=0;j<n&&i<result.size();++j)result[i++]={item,-1};
    for(const auto& [tag,n]:r.tag_ingredients)for(int j=0;j<n&&i<result.size();++j)result[i++]={Block_Types::Air,tag};
    return result;
}
} // namespace Recipe_Book
