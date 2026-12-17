#!/usr/bin/env python3
from game_source_files import read_game_sources
from pathlib import Path
import argparse,zipfile
p=argparse.ArgumentParser();p.add_argument('--archive',type=Path);a=p.parse_args();root=Path(__file__).resolve().parents[1];z=zipfile.ZipFile(a.archive) if a.archive else None
read=lambda n:z.read('OptiCraft/'+n).decode() if z else (root/n).read_text()
g=read_game_sources(Path(__file__).resolve().parents[1], locals().get('z'));h=read('src/core/game/Game.h');app=read('src/core/app/Application.cpp');q=read('src/input/Simulation_Ui_Action_Inbox.h')
def part(s,start,end):
    if start not in s:return ''
    i=s.index(start);j=s.find(end,i+len(start));return s[i:j] if j!=-1 else s[i:]
front=part(g,'void Game::handle_minimap_panel()', 'void Game::apply_minimap_panel(' if 'void Game::apply_minimap_panel(' in g else 'void Game::handle_gameplay_input()')
owner=g.split('void Game::apply_minimap_panel(',1)[1].split('\n}\n',1)[0]
handle=part(app,'class State_Playing', 'void update(float delta_time) override')
update=part(app,'// Frontend captures input and viewport only','void render() override')
render=part(g,'void Game::render_gameplay(', 'bool Game::start_iso_capture(')
checks={
'frontend minimap posts only': 'm_ui_actions.post(' in front and all(x not in front for x in ('m_minimap','m_player_ptr','save_options(','open_chat(','run_command(')),
'owner mutates settings and waypoints': all(x in owner for x in ('m.adjust_setting(','m.edit_named(','m.remove_named(','m.add_waypoint(')),
'owner validates displayed row identities': 'input.matches(settings,m.selection,ordered)' in owner,
'owner never manipulates cursor/chat editor': bool(owner) and all(x not in owner for x in ('set_gameplay_input_active(','open_chat(','m_chat_input','m_input_ptr','m_window_ptr')),
'frontend effect consumed separately': 'game.apply_panel_frontend_effect();' in update and 'take_effect()' in g,
'panel opening establishes session': 'm_minimap.selection=0;m_ui_actions.reset_session()' in g,
'panel closing invalidates session': 'm.panel=Minimap::Panel::None;m_ui_actions.reset_session()' in owner,
'displayed list generation comes from frame': 'm_frame_input_targets.draft().minimap_generation=frame_view->minimap_panel_generation' in render,
'container close is queued in interactive handler': 'request_panel_action(Simulation_Ui_Action_Inbox::Kind::Container_Close)' in handle,
'inventory transitions queued': 'request_panel_action(kind)' in handle and 'request_panel_action(Simulation_Ui_Action_Inbox::Kind::Inventory_Close)' in handle,
'inventory frontend state acknowledged': 'game.frontend_panels()' in update and 'm_frontend_panels' in h,
'owner applies lifecycle commands': all(x in g for x in ('if(action.kind==K::Inventory_Open)','if(action.kind==K::Inventory_Close)','if(action.kind==K::Container_Close)')),
'panel effect reset with session': 'm_effect.reset();' in q and 'publish_effect(' in q,
'options supplied by owner snapshot': 'm.write_options(out)' in owner and 'save_options_with_minimap(effect->minimap_options)' in g,
}
for k,v in checks.items():print(('PASS ' if v else 'FAIL ')+k)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
