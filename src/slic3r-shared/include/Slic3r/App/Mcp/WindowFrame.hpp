#pragma once

namespace Slic3r::App::Platform {
class AbstractRenderCanvas;
} // namespace Slic3r::App::Platform

namespace Slic3r::App::Mcp {

/**
 * @brief Draws a frame of the window at once.
 *
 * @return Whether the frame was drawn. The canvas draws none while the window is hidden, while
 * the GPU is still busy with the previous frame or inside another frame.
 */
bool render_window_frame(Platform::AbstractRenderCanvas& canvas);

} // namespace Slic3r::App::Mcp
