from game_source_files import read_game_sources
from pathlib import Path
import argparse,zipfile
p=argparse.ArgumentParser();p.add_argument('--archive');a=p.parse_args();r=Path(__file__).resolve().parents[1];z=zipfile.ZipFile(a.archive) if a.archive else None
read=lambda n:z.read('OptiCraft/'+n).decode() if z else (r/n).read_text()
g=read_game_sources(Path(__file__).resolve().parents[1], locals().get('z'));h=read('src/core/game/Game.h');u=read('src/core/game/Game_Ui_Frame.h');q=read('src/input/Simulation_Ui_Action_Inbox.h')
def section(start,end):return g[g.index(start):g.index(end,g.index(start)+1)]
handle=section('bool Game::handle_anvil_name_input','void Game::close_container')
front=handle.split('void Game::apply_anvil_text')[0]
char=section('void Game::on_text_char','namespace {')
update=section('void Game::update_text_input','void Game::on_text_char')
drain=section('void Game::process_ui_actions','void Game::inventory_click')
pub=section('void Game::publish_frame_view(','void Game::reset_player_interpolation')
checks={
'anvil editor no raw target pointer':'begin_text_input(&m_anvil_name_draft' not in g and 'Anvil_Name_Input m_anvil_name_input' in h,
'frontend uses displayed panel not container': 'm_frame_input_targets.shown().panel.anvil_editing' in front and 'm_container_session' not in front,
'frontend submits all edit controls':all('post_anvil_text(K::'+x in front for x in ('Anvil_Begin','Anvil_Commit','Anvil_Cancel')),
'character routed as value':'post_anvil_text(Simulation_Ui_Action_Inbox::Kind::Anvil_Character,codepoint)' in char,
'backspace routed as value':'post_anvil_text(K::Anvil_Backspace)' in update,
'commit only on owner':'m_container_session.set_anvil_name(name)' in handle and 'm_container_session.set_anvil_name' not in front,
'queue supports codepoint and text commands':'char32_t codepoint' in q and 'is_anvil_text' in q,
'UI dispatcher handles text without viewport dependency':'apply_anvil_text(action)' in drain and drain.index('apply_anvil_text(action)')<drain.index('action.width !='),
'owner ignores container clicks while editing':'!m_anvil_name_input.editing(action.generation)' in drain,
'publication includes text capabilities':'panel.anvil_can_edit=' in pub and 'panel.anvil_editing=' in pub,
'frontend caches displayed flags':'anvil_can_edit=panel.anvil_can_edit;anvil_editing=panel.anvil_editing;' in u,
'dimension resets UI generation and editor':'m_ui_actions.reset_session();\n    m_anvil_name_input.cancel();\n    m_simulation_commands.reset_world(); // changing dimension' in g,
}
for k,v in checks.items():print(('PASS ' if v else 'FAIL ')+k)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
