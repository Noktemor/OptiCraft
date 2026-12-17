#pragma once

#include "core/game/Dimension_Transition.h"
#include "world/portals/Portal_Transit.h"
#include "world/storage/World_Autosave.h"
#include "world/storage/World_Checkpoint.h"
#include "world/storage/World_File.h"

#include <memory>

// Владелец сессии хранения. Не знает о Game, окне, моделях и потоках
// графики. Клиент паркует симуляцию и останавливает писателей до retire()
// или восстановления; сами блокировки диска хранятся здесь.
class World_Session {
public:
    using Digest=Checkpoint_Integrity::Digest;
    enum class Retirement { Confirmed, Preserve_Work };
    struct Metadata {
        World_File file;
        World_Settings settings;
        Portal_Transit transit;
    };
    struct Prepared_Open {
        Metadata metadata;
        std::string directory;
        std::unique_ptr<World_Checkpoint> checkpoint;
        Prepared_Open(Metadata data,std::string dir,std::unique_ptr<World_Checkpoint> storage)
            : metadata(std::move(data)),directory(std::move(dir)),checkpoint(std::move(storage)) {}
        Prepared_Open(Prepared_Open&&)=default;
        ~Prepared_Open() {
            // Отклонённый кандидат не остаётся владельцем открытых регионов.
            if (checkpoint) try { Region_File::forget_under(checkpoint->working()); } catch (...) {}
        }
    };
    struct Recovery_Point {
        Digest revision;
        std::string dimension;
    };

    static std::optional<Prepared_Open> prepare_open(const std::filesystem::path& root,
        const std::string& directory,std::uint32_t generation);
    static std::filesystem::path dimension_file(const World_File& file,const std::string& dimension,
        const char* basename);

    bool open() const noexcept { return bool(m_checkpoint); }
    const std::string& directory() const noexcept { return m_directory; }
    World_File& file() noexcept { return m_file; }
    const World_File& file() const noexcept { return m_file; }
    World_Settings& settings() noexcept { return m_settings; }
    const World_Settings& settings() const noexcept { return m_settings; }
    World_Checkpoint& checkpoint() noexcept { return *m_checkpoint; }
    const World_Checkpoint& checkpoint() const noexcept { return *m_checkpoint; }
    World_Autosave& autosave() noexcept { return m_autosave; }
    uint64_t generation() const noexcept { return m_generation; }
    Dimension_Transition& transition() noexcept { return m_transition; }
    const Dimension_Transition& transition() const noexcept { return m_transition; }
    bool reload_incomplete() const noexcept { return m_reload_incomplete; }

    Portal_Transit activate(Prepared_Open prepared) noexcept;
    Portal_Transit install_metadata(Metadata metadata) noexcept;
    void retire(Retirement disposition);
    void detach_frames() noexcept;
    std::optional<Recovery_Point> source_revision() const;
    void start_dimension_reload(Recovery_Point source) noexcept;
    void finish_dimension_reload() noexcept;
    std::optional<Metadata> restore_source(std::uint32_t generation);
    template<class Perform,class Recover>
    Dimension_Transition::Result execute_transition(Perform&& perform,Recover&& recover) noexcept {
        const auto result=Dimension_Transition::execute(m_reload_incomplete,
            std::forward<Perform>(perform),std::forward<Recover>(recover));
        if (!m_reload_incomplete) m_recovery.reset();
        return result;
    }

private:
    static std::optional<Metadata> read_metadata(World_Checkpoint& checkpoint,std::uint32_t generation);
    std::unique_ptr<World_Checkpoint> m_checkpoint;
    World_File m_file;
    World_Settings m_settings;
    std::string m_directory;
    World_Autosave m_autosave{World_Autosave::configured_period()};
    Dimension_Transition m_transition;
    std::optional<Recovery_Point> m_recovery;
    uint64_t m_generation=1;
    bool m_reload_incomplete=false;
};
