#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>

namespace Advancements {
enum class Id : unsigned { Scout, Mine, Craft, Smelt, Harvest, Fish, Guard, Crypt, Enchant, Nether, Rift, Count };
struct Definition { std::string_view key; };
inline constexpr std::array<Definition,static_cast<unsigned>(Id::Count)> entries{{
    {"scout"},{"mine"},{"craft"},{"smelt"},{"harvest"},{"fish"},{"guard"},{"crypt"},{"enchant"},{"nether"},{"rift"}
}};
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
        std::string head;unsigned version=0;
        if(!(in>>head>>version)||head!="OPTICRAFT_ADVANCEMENTS"||version!=1)return false;
        std::array<int,entries.size()> parsed;
        for(auto& day:parsed)if(!(in>>day)||day< -1||day>100'000'000)return false;
        in>>std::ws;
        if(in.bad()||!in.eof())return false;
        days_=parsed;ready_=true;dirty_=false;return true;
    }
    void write(std::ostream& out)const{
        out<<"OPTICRAFT_ADVANCEMENTS 1\n";
        for(int day:days_)out<<day<<' ';
        out<<'\n';
    }
    bool earn(Id id,int day){
        const auto n=static_cast<unsigned>(id);
        if(!ready_||n>=days_.size()||days_[n]>=0)return false;
        days_[n]=std::clamp(day,0,100'000'000);dirty_=true;return true;
    }
    std::optional<int> day(Id id)const{
        const auto n=static_cast<unsigned>(id);
        return n<days_.size()&&days_[n]>=0?std::optional<int>(days_[n]):std::nullopt;
    }
    std::size_t count()const{
        return std::ranges::count_if(days_,[](int d){return d>=0;});
    }
    bool dirty()const{return dirty_;}
    bool available()const{return ready_;}
    void snapshot_written(){dirty_=false;}
private:
    std::array<int,entries.size()> days_{};
    bool ready_=true,dirty_=false;
};
}
