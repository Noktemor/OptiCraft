#include "core/game/World_Session.h"
#include "utils/logging/Logger.h"
#include "world/storage/Hardcore_Death.h"
#include "world/dimensions/Dimension.h"
#include <fstream>

namespace fs=std::filesystem;

std::optional<World_Session::Metadata> World_Session::read_metadata(
    World_Checkpoint& checkpoint,uint32_t generation) {
    Metadata result;
    result.file=World_File(checkpoint.working()/"world.json");
    if (!result.file.load(result.settings)||result.settings.generation_algorithm!=generation||
        !find_dimension_info(result.settings.dimension)) return std::nullopt;
    if(Hardcore_Rules::enabled(result.settings.hardcore)){
        const auto marker=Hardcore_Death::read(checkpoint.root_path(),result.settings.seed);
        if(marker==Hardcore_Death::Marker::Invalid){
            LOG_ERROR("Hardcore death marker invalid; refusing to revive this world");
            return std::nullopt;
        }
        if(marker==Hardcore_Death::Marker::Confirmed){
            if(!Hardcore_Rules::dead(result.settings.hardcore))result.settings.hardcore=Hardcore_Rules::State::Dead;
            result.settings.game_mode="spectator";result.settings.difficulty=Hardcore_Rules::base_difficulty(result.settings.hardcore_tier);
        }
    }
    const auto arrival=checkpoint.working()/"portal_arrival.txt";
    std::error_code ec;
    if (fs::exists(arrival,ec)) {
        const auto bytes=fs::file_size(arrival,ec);
        std::ifstream in(arrival);
        if (ec||bytes>1024||!in||!result.transit.read(in,result.settings.dimension)) return std::nullopt;
    } else if (ec) return std::nullopt;
    if (!result.file.prepare_dimension_regions()) {
        Region_File::forget_under(checkpoint.working());
        return std::nullopt;
    }
    return result;
}

std::optional<World_Session::Prepared_Open> World_Session::prepare_open(
    const fs::path& root,const std::string& directory,uint32_t generation) {
    try {
        // Меню читает опубликованный мир. Проверка версии до миграции, чтобы
        // открытие несовместимого старого мира не меняло структуру на диске.
        const auto preview_path=World_Checkpoint::metadata(root);
        World_Settings preview;
        std::optional<uint32_t> preview_hydrology;
        if (!preview_path.empty()) {
            if (!World_File(preview_path).load(preview) ||
                (preview.generation_algorithm!=generation && !(generation>=7u && preview.generation_algorithm>=6u && preview.generation_algorithm<generation))) {
                LOG_ERROR("Unsupported world generation version; create a new world: "+directory);
                return std::nullopt;
            }
            generation=preview.generation_algorithm; // never combine two generation protocols
            preview_hydrology=preview.hydrology_revision;
        }
        auto checkpoint=std::make_unique<World_Checkpoint>();
        // Сначала берём блокировку. Нельзя забывать открытые region-объекты
        // до неё: этот путь может принадлежать другому открытому миру.
        if (!checkpoint->open(root)) return std::nullopt;
        Region_File::forget_under(checkpoint->working());
        auto metadata=read_metadata(*checkpoint,generation);
        if (!metadata|| (preview_hydrology&&metadata->settings.hydrology_revision!=*preview_hydrology)) return std::nullopt;
        return Prepared_Open{std::move(*metadata),directory,std::move(checkpoint)};
    } catch (...) { return std::nullopt; }
}

fs::path World_Session::dimension_file(const World_File& file,const std::string& dimension,const char* basename) {
    const auto suffix=dimension=="overworld"?std::string{}:"_"+dimension;
    return file.get_path().parent_path()/(std::string(basename)+suffix+".txt");
}

Portal_Transit World_Session::activate(Prepared_Open prepared) noexcept {
    // Перед установкой новый мир уже проверен, старый снимок подтверждён.
    m_checkpoint=std::move(prepared.checkpoint);
    m_directory=std::move(prepared.directory);
    return install_metadata(std::move(prepared.metadata));
}

Portal_Transit World_Session::install_metadata(Metadata metadata) noexcept {
    m_file=std::move(metadata.file);
    m_settings=std::move(metadata.settings);
    return std::move(metadata.transit);
}

void World_Session::retire(Retirement disposition) {
    if (m_checkpoint) {
        m_checkpoint->wait_background();
        Region_File::forget_under(m_checkpoint->working());
        if (disposition==Retirement::Confirmed) m_checkpoint->retire_work();
        m_checkpoint.reset();
    }
    m_directory.clear();
    m_transition.clear();
    m_recovery.reset();
    m_reload_incomplete=false;
}

void World_Session::detach_frames() noexcept {
    ++m_generation; // снимки прежнего мира нельзя принять за кадр нового
}

std::optional<World_Session::Recovery_Point> World_Session::source_revision() const {
    if (!open()) return std::nullopt;
    const auto revision=m_checkpoint->diagnostic_base();
    if (!revision) return std::nullopt;
    return Recovery_Point{*revision,m_settings.dimension};
}

void World_Session::start_dimension_reload(Recovery_Point source) noexcept {
    m_recovery=std::move(source);
    m_reload_incomplete=true;
}

void World_Session::finish_dimension_reload() noexcept {
    m_reload_incomplete=false;
    m_recovery.reset();
}

std::optional<World_Session::Metadata> World_Session::restore_source(uint32_t generation) {
    if (!m_checkpoint||!m_reload_incomplete||!m_recovery) return std::nullopt;
    m_checkpoint->wait_background();
    Region_File::forget_under(m_checkpoint->working());
    if (!m_checkpoint->restore_current(m_recovery->revision)) return std::nullopt;
    auto result=read_metadata(*m_checkpoint,generation);
    if (!result || result->settings.dimension!=m_recovery->dimension) return std::nullopt;
    return result;
}
