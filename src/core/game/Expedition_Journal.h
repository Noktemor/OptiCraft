#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <istream>
#include <ostream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>
#include <utility>

// Owned by the simulation. I/O belongs to world open or the parked checkpoint;
// observe() does not open files, start workers, or ask the generator for chunks.
class Expedition_Journal {
public:
    struct Discovery {
        std::string dimension;
        std::string place;
        std::array<int,3> block{};
        int day{};
        bool operator==(const Discovery&) const = default;
    };
    static constexpr std::size_t capacity=256;
    static constexpr std::uintmax_t max_file_size=64*1024;
    static constexpr int max_coordinate=100000000;

    void reset() {
        m_entries.clear();
        break_continuity();
        m_ready=false;
        m_dirty=false;
    }

    bool open(const std::filesystem::path& path) {
        reset();
        std::error_code ec;
        const bool exists=std::filesystem::exists(path,ec);
        if(ec) return false;
        if(!exists) { m_ready=true; return true; }
        const auto size=std::filesystem::file_size(path,ec);
        if(ec || size>max_file_size) return false;
        std::ifstream in(path,std::ios::binary);
        return in && read(in);
    }

    // Require two consecutive samples in the same resolved place. Retain the
    // first position, not the position after the confirmation interval.
    const Discovery* observe(std::string_view dimension,std::string_view place,
                             std::array<int,3> block,int day_seen) {
        if(!m_ready || !valid_key(dimension) || !valid_place(place) || !valid_block(block)) {
            break_continuity();
            return nullptr;
        }
        if(m_recent.dimension==dimension && m_recent.place==place) return nullptr;
        if(m_pending.dimension!=dimension || m_pending.place!=place) {
            m_pending={std::string(dimension),std::string(place),block,day_seen};
            return nullptr;
        }
        m_recent=m_pending;
        m_pending={};
        if(m_entries.size()==capacity || contains(dimension,place)) return nullptr;
        m_entries.push_back(m_recent);
        m_dirty=true;
        return &m_entries.back();
    }

    void break_continuity() { m_pending={}; }
    void change_dimension() { m_pending={};m_recent={}; }
    bool available() const { return m_ready; }
    bool dirty() const { return m_dirty; }
    void snapshot_written() { m_dirty=false; }
    const std::vector<Discovery>& entries() const { return m_entries; }
    const Discovery* find(std::size_t one_based) const {
        if(!one_based || one_based>m_entries.size()) return nullptr;
        return &m_entries[one_based-1];
    }

    void write(std::ostream& out) const {
        out << "OPTICRAFT_EXPEDITION 1\n";
        for(const auto& e:m_entries) {
            out << std::quoted(e.dimension) << ' ' << std::quoted(e.place) << ' '
                << e.block[0] << ' ' << e.block[1] << ' ' << e.block[2] << ' ' << e.day << '\n';
        }
    }

    bool read(std::istream& in) {
        reset();
        std::string header;
        if(!std::getline(in,header) || header!="OPTICRAFT_EXPEDITION 1") return false;
        for(;;) {
            in >> std::ws;
            if(in.bad()) {reset();return false;}
            if(in.eof()) break;
            Discovery e;
            if(m_entries.size()==capacity || in.peek()!='"' || !(in>>std::quoted(e.dimension))) {
                reset();return false;
            }
            in >> std::ws;
            if(in.peek()!='"' || !(in>>std::quoted(e.place)>>e.block[0]>>e.block[1]>>e.block[2]>>e.day) ||
               !valid_key(e.dimension) || !valid_place(e.place) || !valid_block(e.block) ||
               contains(e.dimension,e.place)) {
                reset();return false;
            }
            m_entries.push_back(std::move(e));
        }
        m_ready=true;
        return true;
    }

private:
    std::vector<Discovery> m_entries;
    Discovery m_pending, m_recent;
    bool m_ready=false, m_dirty=false;

    bool contains(std::string_view dimension,std::string_view place) const {
        return std::any_of(m_entries.begin(),m_entries.end(),[&](const Discovery& e) {
            return e.dimension==dimension && e.place==place;
        });
    }
    static bool valid_key(std::string_view s) {
        if(s.empty() || s.size()>48) return false;
        return std::all_of(s.begin(),s.end(),[](unsigned char c) {
            return (c>='a'&&c<='z') || (c>='A'&&c<='Z') || (c>='0'&&c<='9') || c=='_' || c=='-';
        });
    }
    static bool valid_place(std::string_view s) {
        if(s.empty() || s.size()>80) return false;
        return std::all_of(s.begin(),s.end(),[](unsigned char c) { return c>=32 && c!=127; });
    }
    static bool valid_block(const std::array<int,3>& block) {
        return std::all_of(block.begin(),block.end(),[](int v){return v>=-max_coordinate&&v<=max_coordinate;});
    }
};
