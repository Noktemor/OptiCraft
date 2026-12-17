#pragma once

#include "world/logic/Pressure_Plate.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Считает контакты одной пачки датчиков на потоке симуляции. Не владеет
// миром или сущностями: источники тел передаёт вызывающая сторона.
class Pressure_Contact_Sampler {
public:
    enum class Body { Living, Other };

    // Logic_Manager передаёт уникальные датчики в порядке (x, y, z).
    // enumerate вызывается синхронно: visitor и probes не переживают пачку.
    template<class Enumerator>
    void sample(std::span<const Pressure_Plate::Probe> probes, std::span<uint8_t> signals,
                Enumerator&& enumerate) {
        assert(probes.size() == signals.size());
        if (probes.empty() || probes.size() != signals.size()) return;

        // Все результаты обнуляются; ёмкость вектора можно сохранить между тиками.
        m_counts.assign(probes.size(), Count{});
        auto low = probes.front().cell;
        auto high = low;
        bool accepts_items = false;
        bool has_threads = false;
        for (const auto& probe : probes) {
            low = glm::min(low, probe.cell);
            high = glm::max(high, probe.cell);
            accepts_items |= probe.kind != Pressure_Plate::Kind::Living;
            has_threads |= probe.thread;
        }

        enumerate([&](glm::vec3 feet, float radius, Body body) {
            // Один отсев по границам пачки, затем поиск только в клетках под телом.
            if (feet.x + radius < low.x || feet.x - radius >= high.x + 1 ||
                feet.z + radius < low.z || feet.z - radius >= high.z + 1 ||
                feet.y < low.y - .015f || feet.y > high.y + .25f) return;

            Pressure_Plate::contacts(feet, radius, [&](glm::ivec3 cell) {
                const auto key = coordinates(cell);
                const auto probe = std::lower_bound(probes.begin(), probes.end(), key,
                    [](const auto& p, const Key& k) { return coordinates(p.cell) < k; });
                if (probe == probes.end() || probe->cell != cell) return;
                // Если есть нити, сначала перебираем клетки без отступа,
                // затем применяем высоту и отступ конкретного датчика.
                if (has_threads && !Pressure_Plate::overlaps(cell, feet, radius,
                    probe->thread ? 0.f : .125f, probe->thread ? 5.f / 32.f : .25f)) return;

                const bool living = body == Body::Living;
                if (!living && probe->kind == Pressure_Plate::Kind::Living) return;
                auto& count = m_counts[static_cast<std::size_t>(probe - probes.begin())];
                if (count.all < 150u) ++count.all;
                if (living && count.living < 150u) ++count.living;
            }, has_threads ? 0.f : .125f);
        }, accepts_items);

        for (std::size_t i = 0; i < signals.size(); ++i)
            signals[i] = Pressure_Plate::level(probes[i].kind, m_counts[i].living, m_counts[i].all);
    }

private:
    using Key = std::array<int, 3>;
    static Key coordinates(glm::ivec3 position) noexcept { return {position.x, position.y, position.z}; }
    struct Count { uint8_t living=0, all=0; };
    std::vector<Count> m_counts;
};
