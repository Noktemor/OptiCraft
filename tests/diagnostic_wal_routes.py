#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Static integration checks supplement executable tests."""
from pathlib import Path
import json
root=Path(__file__).resolve().parents[1]
def read(p): return (root/p).read_text()
game=read_game_sources(Path(__file__).resolve().parents[1]); header=read('src/core/game/Game.h'); app=read('src/core/app/Application.cpp'); inv=read('src/entities/player/Inventory.cpp'); village=read('src/mobs/village/Village_System.cpp'); cp=read('src/world/storage/World_Checkpoint.h')
checks=[]
def ck(condition,label):
    checks.append(bool(condition)); print(('PASS ' if condition else 'FAIL ')+label)
ck('bool diagnostic_wal_enabled=false;' in read('src/core/game/Game_Options.h'),'default disabled')
ck('key == "diagnostic_wal"' in read('src/core/game/Game_Options.cpp') and 'value == "1"' in read('src/core/game/Game_Options.cpp'),'explicit opt-in')
ck('"diagnostic_wal="' in read('src/core/game/Game_Options.cpp'),'persist option')
ck('if(!m_options.diagnostic_wal_enabled||m_diagnostic_wal.failed())return nullptr;' in header,'disabled/failed route has no observer')
ck('game.set_diagnostic_wal_enabled(!game.diagnostic_wal_enabled())' in app,'menu toggle')
ck('return in_game() ? 15 : 11;' in app and 'return wal_index()+1;' in app,'menu indices with and without world')
for lang in ['ru','en']:
    d=json.loads(read('assets/lang/'+lang+'.json'));ck(all(k in d for k in ['options.diagnostic_wal','options.on','options.off','options.wal_failed']),lang+' localization')
ck('m_villages.trade(id-700,*m_inventory_ptr,feedback,diagnostic_inventory_observer(),this)' in game,'trade route connected')
ck('inventory.exchange_resources(cost,offer.cost_count,item,offer.result_count,observer,context)' in village,'trade forwards hook')
a=inv.index('    if(observer) {',inv.index('Inventory::Exchange_Result Inventory::exchange_resources'));b=inv.index('    // После проверки вместимости',a)
ck(inv.index('observer(context',a)<b,'write ahead precedes commit')
ck('Diagnostic_Inventory_Edit::apply(*m_inventory_ptr,diagnostic_inventory_observer(),this,edit)' in game,'inventory action connected')
ck('m_diagnostic_wal.reset(); // publication may be uncertain' in game,'trace rotated before checkpoint attempt')
ck('m_world_session.checkpoint().working().parent_path()' in game,'trace outside work tree')
ck('return lock_>=0?diagnostic_base_:std::nullopt;' in cp,'no full digest scan on game action')
ck('stage_wal(' not in game and 'stage_replay(' not in game,'no automatic replay')
a=game.index('Dimension_Transition::Result Game::perform_dimension_switch(');b=game.index('bool Game::construct_portal_at(',a);route=game[a:b]
ck(route.index('prepare_world_data(m_world_session.file(),name)')<route.index('if (!save_world())')<route.index('m_world_session.start_dimension_reload('),'prepare pets before destructive transition')
a=game.index('void Game::reload_world(');b=game.index('void Game::register_tick_systems()',a);route=game[a:b]
ck(route.index('m_mobs.clear();')<route.index('m_mobs.install_prepared_pets')<route.index('m_mobs.load_wild'),'install prepared models before other mobs')
ck('if(!load_dimension_pets())throw' not in route,'no destructive fallible pet load')
ck('if(!landing_saved)' in game and 'Dimension transition request rejected' in read('src/commands/Command_System.cpp'),'failed landing not reported as completed')
print(f'ROUTES {sum(checks)}/{len(checks)}');raise SystemExit(not all(checks))
