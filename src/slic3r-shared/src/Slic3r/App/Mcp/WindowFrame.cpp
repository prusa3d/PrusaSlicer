#include "Slic3r/App/Mcp/WindowFrame.hpp"

#include "Slic3r/App/Platform/AbstractRenderCanvas.hpp"
#include "Slic3r/Biz/Platform/ListenerScope.hpp"

namespace Slic3r::App::Mcp {

namespace {

/**
 * @brief Remembers whether the canvas drew a frame.
 */
struct FrameRenderedRecorder final : Platform::IFrameRenderedListener
{
    void on_frame_rendered(int) override
    {
        is_frame_rendered = true;
    }

    bool is_frame_rendered{false};
};

} // namespace

bool render_window_frame(Platform::AbstractRenderCanvas& canvas)
{
    FrameRenderedRecorder frame_rendered_recorder;
    const Biz::ListenerScope<
        Platform::IFrameRenderedListener,
        Platform::AbstractRenderCanvas,
        FrameRenderedRecorder>
        listener_scope{canvas, frame_rendered_recorder};
    canvas.render();
    return frame_rendered_recorder.is_frame_rendered;
}

} // namespace Slic3r::App::Mcp
