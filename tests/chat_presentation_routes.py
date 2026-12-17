from game_source_files import read_game_sources
from pathlib import Path
import argparse,zipfile
p=argparse.ArgumentParser();p.add_argument('--archive');a=p.parse_args();r=Path(__file__).resolve().parents[1];z=zipfile.ZipFile(a.archive) if a.archive else None
read=lambda n:z.read('OptiCraft/'+n).decode() if z else (r/n).read_text()
g=read_game_sources(Path(__file__).resolve().parents[1], locals().get('z'));h=read('src/core/game/Game.h');app=read('src/core/app/Application.cpp')
chat_h=read('src/core/game/Game_Chat.h')
chat=read('src/core/game/Game_Chat.cpp')
def part(start,end):return g[g.index(start):g.index(end,g.index(start)+1)]
pub=part('void Game::publish_frame_view(','void Game::reset_player_interpolation(');push=part('void Game::push_chat_message(','void Game::update_chat(');update=part('void Game::update_chat(','void Game::submit_chat_line(');ui=part('void Game::process_ui_actions(','void Game::inventory_click(')
checks={
'chat owner exchange used':'Chat_Presentation_Exchange m_chat_presentation' in chat_h and 'Game_Chat m_chat' in h,
'log producers do not touch vector':'m_chat.push(text, is_error)' in push and 'm_chat_presentation.push(text, is_error)' in chat_h and 'm_chat_log' not in push,
'draft publication belongs to frontend':'m_chat_presentation.update_frontend(delta_time,true,m_chat_input)' in chat and 'm_chat.update(' in update,
'closed chat still ages':'m_chat_presentation.update_frontend(delta_time,false,m_chat_input)' in chat,
'simulation captures without live draft or log': 'm_chat.capture()' in pub and 'm_chat_presentation.capture()' in chat_h and all(x not in pub for x in ('m_chat_open','m_chat_input','m_chat_log')),
'world reset clears presentation':'m_chat_presentation.reset()' in chat and 'm_chat.reset()' in part('void Game::teardown_world()','bool Game::close_world()'),
'UI dispatcher uses captured viewport':'action.width != width || action.height != height' in ui and 'm_window_ptr' not in ui,
'frontend captures viewport before dispatch':'Gameplay_Step_View::capture(*m_camera_ptr,*m_window_ptr)' in g and 'process_ui_actions(step.view.width,step.view.height)' in g and 'game.process_ui_actions(' not in app,
}
for k,v in checks.items():print(('PASS ' if v else 'FAIL ')+k)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
