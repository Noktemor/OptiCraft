#pragma once

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace Recipe_Knowledge {
inline constexpr auto filename = "recipes_known.txt";
inline constexpr std::string_view header = "OPTICRAFT_RECIPE_KNOWLEDGE 1";
inline constexpr std::size_t max_entries = 4096;
inline constexpr std::size_t max_key_bytes = 96;
inline constexpr std::size_t max_file_bytes = header.size() + 2 + max_entries*(max_key_bytes+2);

inline constexpr bool valid_key(std::string_view key) noexcept {
    if (key.empty() || key.size() > max_key_bytes) return false;
    for (const char c : key) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.')) return false;
    }
    return true;
}

class Ledger {
    using Keys = std::set<std::string,std::less<>>;
public:
    void reset() noexcept { keys_.clear(); available_=true; dirty_=false; }

    bool open(const std::filesystem::path& path) {
        return open(path, [](std::string_view){ return true; });
    }

    // A strict registry may reject unrecognized saved keys without overwriting
    // the file. Otherwise retain well-formed keys across catalog downgrades.
    template<class Recognized>
    bool open(const std::filesystem::path& path, Recognized recognized) {
        reset();
        std::error_code ec;
        const auto status=std::filesystem::symlink_status(path,ec);
        if (status.type()==std::filesystem::file_type::not_found &&
            (!ec || ec == std::errc::no_such_file_or_directory)) return true;
        available_=false;
        if (ec || !std::filesystem::is_regular_file(status)) return false;
        const auto bytes=std::filesystem::file_size(path,ec);
        if (ec || bytes==0 || bytes>max_file_bytes) return false;
        std::ifstream file(path,std::ios::binary);
        if (!file) return false;
        std::string text(static_cast<std::size_t>(bytes),'\0');
        if (!file.read(text.data(),static_cast<std::streamsize>(text.size())) ||
            file.peek()!=std::char_traits<char>::eof() || file.bad()) return false;
        std::string_view rest(text);
        auto line=[&]() -> std::string_view {
            const auto end=rest.find('\n');
            if (end==rest.npos) return {};
            auto value=rest.substr(0,end);
            rest.remove_prefix(end+1);
            if (value.ends_with('\r')) value.remove_suffix(1);
            return value;
        };
        if (line()!=header) return false;
        Keys parsed;
        while (!rest.empty()) {
            if (parsed.size()==max_entries) return false;
            const auto key=line();
            if (!valid_key(key) || !std::invoke(recognized,key) || !parsed.emplace(key).second)
                return false;
        }
        keys_=std::move(parsed);available_=true;return true;
    }

    [[nodiscard]] bool known(std::string_view key) const { return available_ && keys_.contains(key); }
    bool learn(std::string_view key) {
        if (!available_ || !valid_key(key) || keys_.size()==max_entries || keys_.contains(key))
            return false;
        keys_.emplace(key);dirty_=true;return true;
    }
    [[nodiscard]] std::size_t count() const noexcept { return keys_.size(); }
    [[nodiscard]] bool dirty() const noexcept { return dirty_; }
    [[nodiscard]] bool available() const noexcept { return available_; }
    void write(std::ostream& out) const {
        if (!available_) { out.setstate(std::ios::failbit);return; }
        out << header << '\n';
        for (const auto& key : keys_) out << key << '\n';
    }
    void snapshot_written() noexcept { dirty_=false; }

private:
    Keys keys_;
    bool available_=true,dirty_=false;
};
}
