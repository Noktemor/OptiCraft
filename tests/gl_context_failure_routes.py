from pathlib import Path
import sys
root=Path(sys.argv[1]) if len(sys.argv)>1 else Path('.')
c=(root/'src/rendering/capture/Isometric_Capture.cpp').read_text()
r=(root/'src/rendering/Renderer.cpp').read_text()
w=(root/'src/world/generation/Gpu_Worldgen.cpp').read_text()
window=(root/'src/core/app/Window.cpp').read_text()
checks={
 'GLAD does not consume recovery errors': 'gladUninstallGLDebug();' in window,
 'worldgen separates previous errors from new operations': w.count('clear_errors_bounded()')==2,
 'bounded error clearing':'clear_errors_bounded()' in c and 'while (glGetError()' not in c,
 'separate FBO restoration':'Capture_State_Guard state;' in c and 'previous_fbo' not in c,
 'tight CPU packing':'state.tight_cpu_pack()' in c,
 'capture renderer exception guard':'Capture_Render_Guard render_state' in c,
 'planning rollback':'m_region_open = true; // rollback' in c and 'catch (...) {\n    fail("capture planning failed")' in c,
 'update exception boundary':'void Isometric_Capture::update() try' in c and 'capture operation failed' in c,
 'no allocation in pixel cleanup':'m_pixels.shrink_to_fit()' not in c,
 'frame timer exception guard':'Elapsed_Query_Guard elapsed_query' in r and 'gpu_timer_started' not in r,
 'worldgen timer availability before result':'GL_QUERY_RESULT_AVAILABLE' in w and w.index('GL_QUERY_RESULT_AVAILABLE')<w.index('glGetQueryObjectui64v(m_timer_query, GL_QUERY_RESULT'),
}
for name,ok in checks.items():print('PASS' if ok else 'FAIL',name)
print(f'{sum(checks.values())}/{len(checks)}');sys.exit(not all(checks.values()))
