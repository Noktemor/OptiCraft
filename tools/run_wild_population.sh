#!/usr/bin/env bash
# Compile production spawn, unload and restoration paths with minimal graphics/world substitutes.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
root=$(cd "${1:-$here}" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
python3 - "$root" "$tmp" <<'PY'
import sys
from pathlib import Path
root,tmp=map(Path,sys.argv[1:]); s=(root/'src/mobs/Mobs_Update.cpp').read_text()
def section(start,end): return s[s.index(start):s.index(end,s.index(start))]
parts=[]
parts.append(section('    std::optional<glm::vec3> find_ground_spawn(', '    // Пересечение луча'))
if 'int Mobs_Update::remaining_wild_spawn_slots() const' in s:
    parts.append(section('int Mobs_Update::remaining_wild_spawn_slots() const','void Mobs_Update::spawn_missing_pigs('))
parts.append(section('void Mobs_Update::spawn_missing_pigs(','\nnamespace {\n    // Где вид'))
parts.append(section('void Mobs_Update::spawn_missing_horses(','void Mobs_Update::update_breeding('))
parts.append(section('std::size_t Mobs_Update::wild_fauna_count() const','bool Mobs_Update::add_aquatic('))
if 'bool publish_slime_split(' in s:
    parts.append(section('bool publish_slime_split(', 'template<class T> Record common_wild'))
end_wild=next(n for n in ('bool Mobs_Update::equip_hostile_armor_in_cell(', 'void Mobs_Update::visit_pressure_bodies(', 'void Mobs_Update::stage_piston_entities(') if n in s)
parts.append(section('void Mobs_Update::save_wild(',end_wild))
(tmp/'population.inc').write_text('\n'.join(parts))
# Extract the exact land sleep code (prune and horse path), excluding unrelated navigation and target code.
a=section('    const float limit = m_spawn_radius * 1.5f;','    // Сброс прицела')
b=section('    const auto prune =','    { OC_ZONE("Mobs tick::navigation snapshots")')
c=section('    m_horses.erase(std::remove_if(m_horses.begin(), m_horses.end(),','    m_target_aquatic=nullptr;')
(tmp/'land_sleep.inc').write_text(a+b+c)
(tmp/'fauna_phase.inc').write_text(section('    std::erase_if(m_aquatic,[&](const auto& a){auto d=a->position-player.position;' if '    std::erase_if(m_aquatic,[&](const auto& a){auto d=a->position-player.position;' in s else '    std::erase_if(m_aquatic,[&](const auto& a){\n        if(a->is_dying())', '    auto& positions=m_fauna_positions;'))
PY
"${CXX:-g++}" -std=c++20 -O2 -DNDEBUG ${CXXFLAGS:-} -I"$tmp" -I"$root/src" "$here/tests/wild_population.cpp" -o "$tmp/test"
"$tmp/test"
