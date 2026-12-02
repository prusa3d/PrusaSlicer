#include "Slic3r/App/Mcp/ModifyingToolPolicy.hpp"

#include "Slic3r/App/ModalDialog.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/Biz/Platform/IRenderRequestHandler.hpp"

namespace Slic3r::App::Mcp {

ModifyingToolPolicy::ModifyingToolPolicy(
    const Navigator& navigator,
    Biz::Platform::IRenderRequestHandler& render_request_handler
) :
    m_navigator(navigator),
    m_render_request_handler(render_request_handler)
{}

std::optional<std::string> ModifyingToolPolicy::find_reason_to_refuse() const
{
    // The loading dialog closes by itself, so the user should not be asked to close it.
    if (m_navigator.current_modal_dialog() == ModalDialog::LoadingProgress) {
        return "PrusaSlicer is loading a file. Call the tool again when the loading is done. "
               "Until then get_state shows LoadingProgress in open_modal_dialog.";
    }

    if (m_navigator.is_any_modal_dialog_opened()) {
        return "A dialog is open in PrusaSlicer. Ask the user to close it and call the tool again.";
    }

    return std::nullopt;
}

void ModifyingToolPolicy::on_tool_handler_finished()
{
    // The application draws only on demand and a change made by a tool is no user input.
    m_render_request_handler.request_render();
}

} // namespace Slic3r::App::Mcp
