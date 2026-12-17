#!/usr/bin/env python3
from game_source_files import read_game_sources
"""Static integration checks against source or a baseline ZIP. Not a GPU driver test."""
from pathlib import Path
import sys, zipfile
root=Path(__file__).resolve().parents[1]
if len(sys.argv)>1:
    z=zipfile.ZipFile(sys.argv[1]); read=lambda p:z.read('OptiCraft/'+p).decode()
else: read=lambda p:(root/p).read_text()
r=read('src/rendering/Renderer.cpp'); h=read('src/rendering/Renderer.h'); g=read_game_sources(Path(__file__).resolve().parents[1], locals().get('z'))
def body(s,a,b):return s[s.index(a):s.index(b,s.index(a))]
def before(s,a,b):return a in s and b in s and s.index(a)<s.index(b)
poll=body(r,'void Renderer::poll_gpu_readbacks','void Renderer::submit_gpu_batch')
submit=body(r,'void Renderer::submit_gpu_batch','bool Renderer::debug_gpu_section_quads')
cull=body(r,'void Renderer::poll_gpu_cull_stats','void Renderer::prepare_gpu_frame')
loop=body(g,'    while (true) {','bool Game::minimap_panel_open()')
vk=read('src/rendering/vulkan/core/VulkanFrameRuntime.cpp')
mirror=read('src/rendering/vulkan/core/VulkanGameMirror.cpp')
window=read('src/core/app/Window.cpp')
cursor=body(g,'glm::vec2 Game::get_cursor_position()','glm::ivec2 Game::get_window_size()')
render_tail=loop[loop.index('m_frame_clock.set_update_ms(' if 'm_frame_clock.set_update_ms(' in loop else 'm_last_update_cpu_ms = static_cast<float>'): ]
gl_tail=render_tail.split('Frame tail: GPU present (swap)',1)[-1]
present=body(window,'    Outcome present(', 'private:') if '    Outcome present(' in window else ''
driver=body(window,'    void run()','    GLFWwindow* const window_;') if '    void run()' in window else ''
busy=body(gl_tail,'m_window_ptr->swap_buffers([&]{','m_frame_input_targets.finish(presented);') if 'm_window_ptr->swap_buffers([&]{' in gl_tail else ''

checks={
 'failed fence replaced, not retired':before(poll,'Fence::Replace','Fence::Busy') and 'rb.fence = nullptr;\n            break;' in poll,
 'failed map retained until retry budget exhausted':'Read::Retry) break;' in poll,
 'corrupt data not committed':before(poll,'glUnmapBuffer(GL_COPY_READ_BUFFER) == GL_TRUE','m_gpu_stream_counts['),
 'recovery drops only matching pending generation':before(poll,'GL_Readback_Contract::matches(res.gpu_pending_handle','drop_pending_gpu_generation(res);'),
 'recovery requests full rebuild':'Read::Rebuild' in poll and 'res.gpu_regrow = true' in poll,
 'active and pending reads check unique tickets':poll.count('GL_Readback_Contract::matches(')==4,
 'ticket created on each submission':'++m_gpu_readback_serial' in submit and 'rb.tickets.push_back(ticket)' in submit,
 'ticket not reset with ring':'m_gpu_readback_serial = 0' in h and 'm_gpu_readback_serial = 0' not in r,
 'stats slot reserved without fence':'readback.pending = true' in cull and 'if (readback.pending || !readback.buffer)' in cull,
 'stats reject failed unmap':before(cull,'glUnmapBuffer(GL_COPY_READ_BUFFER) == GL_TRUE','m_last_rendered_chunk_count = values[0]'),
 'stats replace failed fence':'Fence::Replace' in cull and 'readback.fence = nullptr;\n            continue;' in cull,
 'test exit checked before frame':before(loop,'OPTICRAFT_EXIT_REQUEST','OC_ZONE("Frame")'),
 'no unnecessary present after exit request':before(loop,'if (!m_is_running || m_window_ptr->should_close()) continue;','m_window_ptr->swap_buffers('),
 'GL frontend detaches before driver work and reacquires before commit':
   before(present,'glfwMakeContextCurrent(nullptr)','pending_=true;') and
   before(present,'done=outcome_;','glfwMakeContextCurrent(window_);') and
   before(gl_tail,'m_window_ptr->swap_buffers([&]{','m_frame_input_targets.finish(presented);'),
 'GL driver detaches after swap and before normal hand-back':
   before(driver,'glfwMakeContextCurrent(window_);','glfwSwapBuffers(window_);') and
   before(driver,'glfwSwapBuffers(window_);','glfwMakeContextCurrent(nullptr);') and
   before(driver,'glfwMakeContextCurrent(nullptr);','outcome_=result;'),
 'no GL draw, transition or checkpoint in busy input service':
   'm_window_ptr->poll_events();' in busy and
   'm_application_ptr->service_playing_while_presenting(dt);' in busy and
   all(x not in busy for x in ('->render(', '->apply_pending_viewport(', 'close_world(', 'shutdown(')),
 'save gate retained on close':'if (close_world() || m_simulation_worker.has_failed()) break;' in loop,
 'shutdown trace identifies checkpoint':'Close world: saving checkpoint' in g and 'Close world: checkpoint confirmed' in g,
 'exit after update prevents graphics entry':before(render_tail,'if (!m_is_running || m_window_ptr->should_close()) continue;','m_window_ptr->apply_pending_viewport();'),
 'Vulkan framebuffer queried only during initialization':vk.count('glfwGetFramebufferSize(')==1 and 'glfwGetFramebufferSize(' in body(vk,'void VulkanFrameRuntime::initialize','void VulkanFrameRuntime::selectDevice'),
 'Vulkan present consumes dimensions and close request': 'runtime_.setFramebufferSize(framebufferWidth, framebufferHeight);' in mirror and 'glfwWindowShouldClose(' not in mirror and ('m_vulkan_game_mirror->present(m_window_ptr->get_width(),' in g or ('const int width=m_window_ptr->get_width(),height=m_window_ptr->get_height();' in g and 'submission_worker->submit([mirror,chunks,worldgen,width,height,' in g and 'mirror->present(width,height,false);' in g)),
 'cursor reads use frontend snapshot': 'cursor_position()' in cursor and 'glfwGetCursorPos(' not in cursor,
 'cursor sample refreshed after polling and switching': ('void Window::sample_cursor_position()' in window and before(body(window,'void Window::poll_events()','void Window::sample_cursor_position()'),'glfwPollEvents();','sample_cursor_position();') and before(body(window,'void Window::select_vulkan','bool Window::should_close'),'glfwShowWindow(next);','sample_cursor_position();')),

}
for label,ok in checks.items():print(('PASS ' if ok else 'FAIL ')+label)
print(f'{sum(checks.values())}/{len(checks)} routes passed');sys.exit(not all(checks.values()))
