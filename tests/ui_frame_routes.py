#!/usr/bin/env python3
from game_source_files import read_game_sources
from pathlib import Path
import argparse,zipfile
p=argparse.ArgumentParser();p.add_argument('--archive',type=Path);a=p.parse_args();root=Path(__file__).resolve().parents[1];z=zipfile.ZipFile(a.archive) if a.archive else None
read=lambda n:z.read('OptiCraft/'+n).decode() if z else (root/n).read_text()
g=read_game_sources(Path(__file__).resolve().parents[1], locals().get('z')); app=read('src/core/app/Application.cpp'); f=read('src/core/game/Game_Frame_Exchange.h')
section=lambda start,end:g[g.index(start):g.index(end,g.index(start)+1)]
inv=section('void Game::draw_inventory_overlay(','void Game::draw_inventory_model_preview(')
con=section('void Game::draw_container_overlay(','void Game::container_click(')
render=section('void Game::render_gameplay(','bool Game::start_iso_capture(')
pub=section('void Game::publish_frame_view(','void Game::reset_player_interpolation(')
post=section('void Game::post_ui_action(','void Game::process_ui_actions(')
checks={
'frame owns immutable UI':'std::shared_ptr<const Game_Ui_Frame> ui;' in f,
'no live inventory or build in inventory drawing':'m_inventory_ptr' not in inv and 'build_inventory_panel(' not in inv,
'no live container or trade in container drawing':all(x not in con for x in ('m_container_session','m_villages','m_inventory_ptr','build_trade_panel(','build_container_panel(')),
'panel prepared on simulation side':all(x in pub for x in ('build_inventory_panel(','build_trade_panel(','build_container_panel(')),
'anvil display state owned by simulation':'remember_anvil_display()' in pub and 'remember_anvil_display()' not in con,
'enchant and anvil display use captured values':all(x in con for x in ('m_frame_input_targets.draft().anvil_token=v.anvil_token','m_frame_input_targets.draft().enchant_seed=v.enchant_seed','m_frame_input_targets.draft().enchant_generation=v.generation')),
'UI session validation':'m_frame_input_targets.shown().panel.accepts(' in post and 'm_frame_input_targets.draft().panel.presented(' in inv and 'm_frame_input_targets.draft().panel.presented(' in con,
'chat captured without live reads in render':'m_chat.capture()' in pub and 'ui->chat=std::move(*chat)' in pub and all(x not in render for x in ('m_chat_log','m_chat_input','m_chat_open')),
'F3 captures simulation values without live reads':all(x in pub and x not in render for x in ('m_tick.backlog_ticks()','m_mobs.debug_counts()','m_mobs.debug_target_lines()','get_biome_name(','get_work_stats()')),
'render uses captured chunk count':'log_stats(frame_view->logical_feet,frame_view->chunks_loaded)' in render,
'one retained frame supplies panels and main HUD':'draw_inventory_overlay(*frame_view)' in render and 'draw_container_overlay(*frame_view)' in render and render.count('m_render_frame.acquire()')==1 and 'render_frame->game' in render and 'm_frame_view.acquire()' not in render,
'playing state does not probe live game state when drawing':'game.render_gameplay(!m_is_paused, true);' in app and 'game.draw_container_overlay()' not in app,
'no optional UI allocation for inactive UI':'if(m_inventory_panel_open || is_container_open() || chat_visible || m_show_debug_hud)' in pub,
}
for k,v in checks.items():print(('PASS ' if v else 'FAIL ')+k)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
