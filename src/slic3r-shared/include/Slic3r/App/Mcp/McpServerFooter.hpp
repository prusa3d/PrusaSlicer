#pragma once

#include <cstdint>
#include <string>

#include "Slic3r/App/Mcp/McpServerStatus.hpp"
#include "Slic3r/App/Yoga/Item.hpp"
#include "Slic3r/Biz/Lifetime.hpp"
#include "Slic3r/Biz/Platform/ListenerScope.hpp"

namespace Slic3r::App::Yoga {
class LayoutButton;
class Text;
} // namespace Slic3r::App::Yoga

namespace Slic3r::App::Mcp {

/**
 * @brief Shows the API key, the state, the address and the configuration for AI agents of the MCP
 * server in the Preferences. Each has its own row that looks like the rows of the settings above.
 */
class McpServerFooter : public Yoga::Item, public IMcpServerStatusListener
{
public:
    explicit McpServerFooter(McpServerStatusModel& status_model);

    void on_mcp_server_status_changed(const McpServerStatus& status) override;

private:
    void add_key_row();
    void add_status_row();
    void add_address_row();
    void add_agent_configuration_row();
    /**
     * @brief Copies the text and shows on the button for two seconds that it copied it.
     */
    void copy_to_clipboard(Yoga::LayoutButton& copy_button, const std::string& text);
    /**
     * @brief Shows the usual label on all Copy buttons again.
     */
    void show_copy_labels();

    McpServerStatusModel& m_status_model;
    /// Shown only while the server runs with the API key or did not start for lack of the key.
    Yoga::Item* m_key_row{nullptr};
    Yoga::Text* m_key_text{nullptr};
    /// Shown only while there is a key to copy.
    Yoga::LayoutButton* m_copy_key_button{nullptr};
    /// Shown only while the server does not run because the API key is not available.
    Yoga::LayoutButton* m_retry_button{nullptr};
    Yoga::Text* m_status_text{nullptr};
    /// Shown only while the server runs.
    Yoga::Item* m_address_row{nullptr};
    Yoga::Text* m_address_text{nullptr};
    Yoga::LayoutButton* m_copy_address_button{nullptr};
    /// Shown only while the server runs.
    Yoga::Item* m_agent_configuration_row{nullptr};
    Yoga::LayoutButton* m_copy_configuration_button{nullptr};
    /// Grows with each copy, so that only the timer of the last copy shows the usual labels again.
    std::uint64_t m_copied_label_generation{0};

    Biz::ListenerScope<IMcpServerStatusListener, McpServerStatusModel, McpServerFooter>
        m_status_listener_scope;
    /// Lets a timer that fires after the footer is gone do nothing.
    Biz::Lifetime m_lifetime;
};

} // namespace Slic3r::App::Mcp
