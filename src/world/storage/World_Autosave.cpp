#include "world/storage/World_Autosave.h"

#include <cstdlib>

std::chrono::seconds World_Autosave::configured_period() {
    if (const char* value = std::getenv("OPTICRAFT_AUTOSAVE_SECONDS")) {
        char* end = nullptr;
        const auto seconds = std::strtol(value, &end, 10);
        // Пропускаем неполный ввод и интервалы, вызывающие постоянное сохранение.
        if (end != value && *end == '\0' && seconds >= 5 && seconds <= 3600) {
            return std::chrono::seconds(seconds);
        }
    }
    return std::chrono::seconds(120);
}
