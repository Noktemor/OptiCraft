#pragma once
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
static_assert(legacy_count==11&&v2_count==13&&v3_count==14&&v4_count==20&&
              v4_count==static_cast<unsigned>(Id::Count));
inline constexpr std::array<Definition,static_cast<unsigned>(Id::Count)> entries{{
    {"scout"},{"mine"},{"craft"},{"smelt"},{"harvest"},{"fish"},{"guard"},{"crypt"},{"enchant"},{"nether"},
    {"rift",Id::Count,1},{"rift_expedition",Id::Rift,2},{"rift_glide",Id::Rift_Expedition,3},
    {"rift_watch",Id::Rift},
    {"alchemy_brew",Id::Count},{"alchemy_cure",Id::Alchemy_Brew},
    {"market_sale",Id::Count},{"market_supply",Id::Market_Sale},
    // Historical v4 rows: retain their numeric IDs, saved values and
    // validation relationship, but no longer present or earn them.
    {"knight_seal",Id::Count,0,false},{"knight_crown",Id::Knight_Seal,0,false}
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
        const bool v4=version=="4";
        std::size_t size=v4?v4_count:0;
        if(!v4){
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
            if(v4){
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
        in>>std::ws;
        if(in.bad()||!in.eof())return false;
        days_=parsed;ready_=true;dirty_=false;return true;
    }
    void write(std::ostream& out)const{
        // Preserve identical v1–v3 writes until any new branch actually earns progress.
        const bool new_progress=std::any_of(days_.begin()+v3_count,days_.end(),[](int d){return d>=0;});
        const unsigned version=new_progress?4u:(day(Id::Rift_Watch)?3u:(day(Id::Rift_Expedition)?2u:1u));
        out<<"OPTICRAFT_ADVANCEMENTS "<<version<<'\n';
        const auto size=version==1?legacy_count:version==2?v2_count:version==3?v3_count:v4_count;
        for(std::size_t i=0;i<size;++i)out<<days_[i]<<' ';
        out<<'\n';
    }
    bool eligible(Id id)const noexcept {
        const auto n=static_cast<unsigned>(id);
        if(!ready_||!visible(id)||days_[n]>=0)return false;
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
    bool dirty()const{return dirty_;}
    bool available()const{return ready_;}
    void snapshot_written(){dirty_=false;}
private:
    std::array<int,entries.size()> days_{};
    bool ready_=true,dirty_=false;
};
}
