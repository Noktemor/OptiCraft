#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Source contracts only; they do not execute a complete Game frame."""
from pathlib import Path
import argparse,zipfile
p=argparse.ArgumentParser();p.add_argument('--archive',type=Path);a=p.parse_args()
root=Path(__file__).resolve().parents[1]
z=zipfile.ZipFile(a.archive) if a.archive else None
def read(name):return z.read('OptiCraft/'+name).decode() if z else (root/name).read_text()
g=read_game_sources(Path(__file__).resolve().parents[1], locals().get('z'));h=read('src/core/game/Game.h');r=read('src/rendering/vulkan/core/VulkanFrameRuntime.h')
f=g[g.index('void Game::render_gameplay('):g.index('bool Game::start_iso_capture(')]
pub=g[g.index('void Game::publish_frame_view('):g.index('void Game::reset_player_interpolation(')]
run=g[g.index('void Game::run()'):g.index('void Game::',g.index('void Game::run()')+len('void Game::run()'))]
def ordered(s,*keys):
    pos=-1
    for k in keys:
        pos=s.find(k,pos+1)
        if pos<0:return False
    return True
checks={
 'debug injection requires exact environment opt-in':'std::string_view(lossTestEnv)=="1"' in run and 'if(lossTestEnabled && m_vulkan_game_mirror &&' in run,
 'F9 edge captured only for loaded world':'true,is_world_loaded(),request_loss' in run and 'pending_key_press(GLFW_KEY_F9)' in run and 'std::exchange(pending_loss_test,false)' in run,
 'synthetic loss uses same health latch':ordered(r,'bool injectDebugDeviceLoss(','if (!enabled || !worldLoaded || !pressed || deviceLost()) return false;','observeResult(VK_ERROR_DEVICE_LOST);'),
 'injection precedes portal gate and frame exception boundary':ordered(run,'injectDebugDeviceLoss(','worldgenRuntime().deviceLost()','process_dimension_transition();','frameSlotReady()','recover_vulkan_render(error);'),
 'fallback selection logged only after switch':ordered(run,'switch_to_opengl();','Vulkan recovery: OpenGL fallback selected'),
 'one frame handle before rendering begins':ordered(f,'m_render_frame.acquire();','if (!frame_view) return;','begin_scene(') and f.count('m_render_frame.acquire()')==1 and 'render_frame->game' in f and 'm_frame_view.acquire()' not in f,
 'authoritative player captured by simulation owner':all(t in pub for t in ['status.health = m_player_ptr->get_health()','status.capture_effects(effects.slots())','status.xp_level = m_inventory_ptr->xp_level()','status.bow_charge = m_bow_charge','m_frame_view.publish(std::move(frame))']),
 'both backend body visibility uses snapshot':f.count('player_frame.show_body()')==2,
 'no direct Player read in main render routine':'m_player_ptr' not in f,
 'night vision comes from same snapshot':'player_frame.night_vision_floor' in f and 'static float terrain_ambient(float ambient, float floor)' in h,
 'effect HUD and F3 use captured values':'player_frame.effects()' in f and 'stats.effects_line=describe_effects(status.effects())' in pub and 'Hud_Debug_Stats stats=*frame_view->ui->debug' in f,
 'no direct XP or selected-slot queries':all(t not in f for t in ['m_inventory_ptr->xp_level()','m_inventory_ptr->xp_progress()','m_inventory_ptr->get_selected_index()','m_inventory_ptr->get_selected_block()']),
 'no fallback to mutable player pose':'visual_player_pose()' not in f and 'current_player_pose()' not in f,
 'visual tick time captured with status':'float(frame_view->simulation_tick%120000u)' in f,
 'interpolation reset does not publish incomplete tick':'if (!simulation_owns_view()) publish_frame_view();' in g and 'return m_in_simulation_step || m_tick.in_tick();' in h,
}
for k,v in checks.items():print(('PASS ' if v else 'FAIL ')+k)
print(f'RESULT {sum(checks.values())}/{len(checks)}');raise SystemExit(not all(checks.values()))
