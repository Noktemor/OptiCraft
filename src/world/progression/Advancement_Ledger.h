#pragma once
#include "Husbandry_Criteria.h"
#include "Hunting_Criteria.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>

namespace Advancements {
enum class Id : unsigned {
    Scout, Mine, Craft, Smelt, Harvest, Fish, Guard, Crypt, Enchant, Nether, Rift,
    Rift_Expedition, Rift_Glide, Rift_Watch,
    Alchemy_Brew, Alchemy_Cure, Market_Sale, Market_Supply, Knight_Seal, Knight_Crown,
    Iron, Diamond, Sleep,
    Cobblestone, Stone_Pick, Iron_Pick, Iron_Armor, Diamond_Armor, Lava_Bucket, Tame_Animal, Breed_Animal, Breed_All,
    Hunt_First, Hunt_All, Take_Aim,
    Count
};
struct Definition {
    std::string_view key;
    Id prerequisite=Id::Count;
    unsigned rift_step=0;
    bool visible=true;
};
inline constexpr std::size_t legacy_count=static_cast<unsigned>(Id::Rift)+1;
inline constexpr std::size_t v2_count=static_cast<unsigned>(Id::Rift_Glide)+1;
inline constexpr std::size_t v3_count=static_cast<unsigned>(Id::Rift_Watch)+1;
inline constexpr std::size_t v4_count=static_cast<unsigned>(Id::Knight_Crown)+1;
inline constexpr std::size_t v5_count=static_cast<unsigned>(Id::Sleep)+1;
inline constexpr std::size_t v6_count=static_cast<unsigned>(Id::Lava_Bucket)+1;
inline constexpr std::size_t v7_count=static_cast<unsigned>(Id::Breed_Animal)+1;
inline constexpr std::size_t v8_count=static_cast<unsigned>(Id::Breed_All)+1;
inline constexpr std::size_t v9_count=static_cast<unsigned>(Id::Take_Aim)+1;
static_assert(legacy_count==11&&v2_count==13&&v3_count==14&&v4_count==20&&
              v5_count==23&&v6_count==29&&v7_count==31&&v8_count==32&&v9_count==35&&v9_count==static_cast<unsigned>(Id::Count));
inline constexpr std::array<Definition,static_cast<unsigned>(Id::Count)> entries{{
    {"scout"},{"mine"},{"craft"},{"smelt"},{"harvest"},{"fish"},{"guard"},{"crypt"},{"enchant"},{"nether"},
    {"rift",Id::Count,1},{"rift_expedition",Id::Rift,2},{"rift_glide",Id::Rift_Expedition,3},
    {"rift_watch",Id::Rift},
    {"alchemy_brew",Id::Count},{"alchemy_cure",Id::Alchemy_Brew},
    {"market_sale",Id::Count},{"market_supply",Id::Market_Sale},
    // Historical v4 rows: retain their numeric IDs, saved values and
    // validation relationship, but no longer present or earn them.
    {"knight_seal",Id::Count,0,false},{"knight_crown",Id::Knight_Seal,0,false},
    {"iron"},{"diamond"},{"sleep"},
    {"cobblestone"},{"stone_pick"},{"iron_pick"},{"iron_armor"},{"diamond_armor"},{"lava_bucket"},
    {"tame_animal"},{"breed_animal"},{"breed_all",Id::Breed_Animal},
    {"hunt_first"},{"hunt_all",Id::Hunt_First},{"take_aim"}
}};
static_assert([]{
    for(std::size_t i=0;i<entries.size();++i){
        if(entries[i].key.empty())return false;
        const Id parent=entries[i].prerequisite;
        if(parent!=Id::Count&&static_cast<unsigned>(parent)>=i)return false;
        for(std::size_t j=0;j<i;++j)if(entries[j].key==entries[i].key)return false;
    }
    return true;
}(),"An advancement is a root or follows an existing earlier unique key.");
constexpr bool visible(Id id) noexcept {
    const auto n=static_cast<unsigned>(id);
    return n<entries.size()&&entries[n].visible;
}
inline constexpr auto visible_ids=[]{
    constexpr auto size=std::ranges::count_if(entries,[](const Definition& d){return d.visible;});
    std::array<Id,size> ids{};
    std::size_t at=0;
    for(std::size_t i=0;i<entries.size();++i)if(entries[i].visible)ids[at++]=static_cast<Id>(i);
    return ids;
}();
static_assert(!visible_ids.empty());
class Ledger {
public:
    Ledger(){days_.fill(-1);}
    void reset(){*this=Ledger{};}
    bool open(const std::filesystem::path& path){
        reset();
        std::error_code ec;
        if(!std::filesystem::exists(path,ec)){ready_=!ec;return ready_;}
        const auto bytes=std::filesystem::file_size(path,ec);
        if(ec||bytes>4096)return ready_=false;
        std::ifstream file(path);
        if(!file||!read(file))return ready_=false;
        return true;
    }
    bool read(std::istream& in){
        std::string head,version;
        if(!(in>>head>>version)||head!="OPTICRAFT_ADVANCEMENTS")return false;
        const bool modern=version=="4"||version=="5"||version=="6"||version=="7"||version=="8"||version=="9";
        std::size_t size=version=="4"?v4_count:version=="5"?v5_count:version=="6"?v6_count:version=="7"?v7_count:version=="8"?v8_count:version=="9"?v9_count:0;
        if(!modern){
            // Historical versions accept integer header spellings such as 01.
            std::string_view token=version;
            if(token.starts_with('+'))token.remove_prefix(1);
            unsigned old=0;
            const auto [end,error]=std::from_chars(token.data(),token.data()+token.size(),old);
            if(error!=std::errc{}||end!=token.data()+token.size())return false;
            size=old==1?legacy_count:old==2?v2_count:old==3?v3_count:0;
            if(!size)return false;
        }
        std::array<int,entries.size()> parsed;parsed.fill(-1);
        for(std::size_t i=0;i<size;++i){
            if(modern){
                std::string entry;
                if(!(in>>entry))return false;
                const auto [end,error]=std::from_chars(entry.data(),entry.data()+entry.size(),parsed[i]);
                if(error!=std::errc{}||end!=entry.data()+entry.size())return false;
            }else if(!(in>>parsed[i]))return false;
            if(parsed[i]< -1||parsed[i]>100'000'000)return false;
        }
        for(std::size_t i=0;i<size;++i){
            const auto parent=entries[i].prerequisite;
            if(parsed[i]<0||parent==Id::Count)continue; // explicit roots, including v4
            const auto prior=static_cast<unsigned>(parent);
            if(prior>=i||parsed[prior]<0)return false;
        }
        Husbandry::Mask bred=0;
        if(version=="8"||version=="9"){
            std::string token;
            if(!(in>>token))return false;
            const auto [end,error]=std::from_chars(token.data(),token.data()+token.size(),bred);
            if(error!=std::errc{}||end!=token.data()+token.size()||(bred&~Husbandry::all))return false;
            if(bred&&parsed[static_cast<unsigned>(Id::Breed_Animal)]<0)return false;
            if(parsed[static_cast<unsigned>(Id::Breed_All)]>=0&&(bred&Husbandry::required)!=Husbandry::required)return false;
        }
        Hunting::Mask hunted=0;
        if(version=="9"){
            std::string token;if(!(in>>token))return false;
            const auto [end,error]=std::from_chars(token.data(),token.data()+token.size(),hunted);
            if(error!=std::errc{}||end!=token.data()+token.size()||(hunted&~Hunting::all))return false;
            if(hunted&&parsed[static_cast<unsigned>(Id::Hunt_First)]<0)return false;
            if(parsed[static_cast<unsigned>(Id::Hunt_All)]>=0&&(hunted&Hunting::required)!=Hunting::required)return false;
        }
        in>>std::ws;
        if(in.bad()||!in.eof())return false;
        days_=parsed;bred_=bred;hunted_=hunted;ready_=true;dirty_=false;return true;
    }
    void write(std::ostream& out)const{
        // Use the smallest encoding that represents every earned row, including archived rows.
        const bool v9_progress=hunted_!=0||std::any_of(days_.begin()+v8_count,days_.end(),[](int d){return d>=0;});
        const bool v8_progress=bred_!=0||day(Id::Breed_All).has_value();
        const bool v7_progress=std::any_of(days_.begin()+v6_count,days_.begin()+v7_count,[](int d){return d>=0;});
        const bool v6_progress=std::any_of(days_.begin()+v5_count,days_.begin()+v6_count,[](int d){return d>=0;});
        const bool v5_progress=std::any_of(days_.begin()+v4_count,days_.begin()+v5_count,[](int d){return d>=0;});
        const bool v4_progress=std::any_of(days_.begin()+v3_count,days_.begin()+v4_count,[](int d){return d>=0;});
        const unsigned version=v9_progress?9u:v8_progress?8u:v7_progress?7u:v6_progress?6u:v5_progress?5u:v4_progress?4u:(day(Id::Rift_Watch)?3u:(day(Id::Rift_Expedition)?2u:1u));
        out<<"OPTICRAFT_ADVANCEMENTS "<<version<<'\n';
        const auto size=version==1?legacy_count:version==2?v2_count:version==3?v3_count:version==4?v4_count:version==5?v5_count:version==6?v6_count:version==7?v7_count:version==8?v8_count:v9_count;
        for(std::size_t i=0;i<size;++i)out<<days_[i]<<' ';
        out<<'\n';
        if(version>=8)out<<bred_<<'\n';
        if(version>=9)out<<hunted_<<'\n';
    }
    bool eligible(Id id)const noexcept {
        const auto n=static_cast<unsigned>(id);
        if(!ready_||!visible(id)||days_[n]>=0)return false;
        if(id==Id::Breed_All&&(bred_&Husbandry::required)!=Husbandry::required)return false;
        if(id==Id::Hunt_All&&(hunted_&Hunting::required)!=Hunting::required)return false;
        const auto prior=entries[n].prerequisite;
        return prior==Id::Count||day(prior).has_value();
    }
    bool earn(Id id,int day){
        const auto n=static_cast<unsigned>(id);
        if(!eligible(id))return false;
        days_[n]=std::clamp(day,0,100'000'000);dirty_=true;return true;
    }
    std::optional<int> day(Id id)const{
        const auto n=static_cast<unsigned>(id);
        return visible(id)&&days_[n]>=0?std::optional<int>(days_[n]):std::nullopt;
    }
    std::size_t count()const{
        return std::ranges::count_if(visible_ids,[&](Id id){return day(id).has_value();});
    }
    bool record_breeding(Husbandry::Mask mask)noexcept{
        if(!ready_||!day(Id::Breed_Animal)||(mask&~Husbandry::all)||(mask&~bred_)==0)return false;
        bred_|=mask;dirty_=true;return true;
    }
    bool record_hunting(Hunting::Mask mask)noexcept{
        if(!ready_||!day(Id::Hunt_First)||(mask&~Hunting::all)||(mask&~hunted_)==0)return false;
        hunted_|=mask;dirty_=true;return true;
    }
    Hunting::Mask hunted_mask()const noexcept{return hunted_;}
    unsigned hunted_count()const noexcept{return std::popcount(hunted_&Hunting::required);}
    Husbandry::Mask bred_mask()const noexcept{return bred_;}
    unsigned bred_count()const noexcept{return std::popcount(bred_&Husbandry::required);}
    bool dirty()const{return dirty_;}
    bool available()const{return ready_;}
    void snapshot_written(){dirty_=false;}
private:
    std::array<int,entries.size()> days_{};
    Husbandry::Mask bred_=0;
    Hunting::Mask hunted_=0;
    bool ready_=true,dirty_=false;
};
}
