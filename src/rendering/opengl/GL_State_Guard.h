#pragma once
#include <glad/gl.h>
#include <cstddef>

// Optional operations must not leave the shared OpenGL context in a different
// framebuffer/readback state, including when CPU allocation or rendering throws.
namespace OptiCraft::GL {
inline bool clear_errors_bounded() noexcept {
    for (unsigned i=0; i<16; ++i) {
        const auto error=glGetError();
        if (error==GL_NO_ERROR) return true;
        if (error==0x0507u /* GL_CONTEXT_LOST (not in older glad headers) */) return false;
    }
    return false;
}

class Capture_State_Guard final {
    GLint draw_=0,read_=0,renderbuffer_=0,viewport_[4]{},pack_buffer_=0;
    GLint alignment_=4,row_length_=0,skip_rows_=0,skip_pixels_=0;
public:
    Capture_State_Guard() noexcept {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw_);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read_);
        glGetIntegerv(GL_RENDERBUFFER_BINDING,&renderbuffer_);
        glGetIntegerv(GL_VIEWPORT,viewport_);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&pack_buffer_);
        glGetIntegerv(GL_PACK_ALIGNMENT,&alignment_);
        glGetIntegerv(GL_PACK_ROW_LENGTH,&row_length_);
        glGetIntegerv(GL_PACK_SKIP_ROWS,&skip_rows_);
        glGetIntegerv(GL_PACK_SKIP_PIXELS,&skip_pixels_);
    }
    Capture_State_Guard(const Capture_State_Guard&)=delete;
    Capture_State_Guard& operator=(const Capture_State_Guard&)=delete;
    ~Capture_State_Guard() noexcept {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,static_cast<GLuint>(draw_));
        glBindFramebuffer(GL_READ_FRAMEBUFFER,static_cast<GLuint>(read_));
        glBindRenderbuffer(GL_RENDERBUFFER,static_cast<GLuint>(renderbuffer_));
        glViewport(viewport_[0],viewport_[1],viewport_[2],viewport_[3]);
        glBindBuffer(GL_PIXEL_PACK_BUFFER,static_cast<GLuint>(pack_buffer_));
        glPixelStorei(GL_PACK_ALIGNMENT,alignment_);
        glPixelStorei(GL_PACK_ROW_LENGTH,row_length_);
        glPixelStorei(GL_PACK_SKIP_ROWS,skip_rows_);
        glPixelStorei(GL_PACK_SKIP_PIXELS,skip_pixels_);
    }
    // glReadPixels receives a CPU pointer, never a byte offset into an old PBO.
    void tight_cpu_pack() noexcept {
        glBindBuffer(GL_PIXEL_PACK_BUFFER,0);
        glPixelStorei(GL_PACK_ALIGNMENT,1);
        glPixelStorei(GL_PACK_ROW_LENGTH,0);
        glPixelStorei(GL_PACK_SKIP_ROWS,0);
        glPixelStorei(GL_PACK_SKIP_PIXELS,0);
    }
};

// Close a frame timer on every exit, including a failed allocation or a
// worker exception. A started query remains reserved until it is available.
class Elapsed_Query_Guard final {
    bool& pending_;
    std::size_t& write_;
    const std::size_t slots_;
    bool started_=false;
public:
    Elapsed_Query_Guard(bool& pending,std::size_t& write,std::size_t slots) noexcept
        :pending_(pending),write_(write),slots_(slots) {}
    Elapsed_Query_Guard(const Elapsed_Query_Guard&)=delete;
    Elapsed_Query_Guard& operator=(const Elapsed_Query_Guard&)=delete;
    void begin(GLuint query) noexcept {
        if(!query || pending_ || started_) return;
        glBeginQuery(GL_TIME_ELAPSED,query);
        started_=true;
    }
    ~Elapsed_Query_Guard() noexcept {
        if(!started_) return;
        glEndQuery(GL_TIME_ELAPSED);
        pending_=true;
        write_=(write_+1)%slots_;
    }
};

template<class Renderer> class Capture_Render_Guard final {
    Renderer& renderer_;
    bool occlusion_,sync_;
public:
    explicit Capture_Render_Guard(Renderer& r) noexcept
        :renderer_(r),occlusion_(r.is_occlusion_enabled()),sync_(r.is_gpu_sync_residency_enabled()) {
        r.set_occlusion_enabled(false);r.set_gpu_sync_residency(true);
    }
    Capture_Render_Guard(const Capture_Render_Guard&)=delete;
    Capture_Render_Guard& operator=(const Capture_Render_Guard&)=delete;
    ~Capture_Render_Guard() noexcept {
        renderer_.set_gpu_sync_residency(sync_);renderer_.set_occlusion_enabled(occlusion_);
    }
};
}
