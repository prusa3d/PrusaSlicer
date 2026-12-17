#include "Slic3r/App/Mcp/McpServerStatusNotification.hpp"

#include <chrono>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>

#include "Slic3r/App/AppConfigInteractor.hpp"
#include "Slic3r/App/Mcp/McpServerStatusText.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/App/PopNotification/PopNotificationCenter.hpp"
#include "Slic3r/Biz/I18N.hpp"

namespace Slic3r::App::Mcp {

using PopNotification::PopNotificationButtonData;
using PopNotification::PopNotificationData;
using PopNotification::PopNotificationLayoutHeaderTextButtons;
using PopNotification::PopNotificationLevel;
using PopNotification::PopNotificationType;

McpServerStatusNotification::McpServerStatusNotification(
    McpServerStatusModel& status_model,
    PopNotification::PopNotificationCenter& pop_notification_center,
    Navigator& navigator,
    AppConfigInteractor& app_config_interactor
) :
    m_pop_notification_center(pop_notification_center),
    m_navigator(navigator),
    m_app_config_interactor(app_config_interactor),
    m_status_listener_scope(status_model, *this)
{}

void McpServerStatusNotification::on_mcp_server_status_changed(const McpServerStatus& status)
{
    if (status.state != McpServerState::Failed) {
        m_pop_notification_center.close_notifications_of_type(
            PopNotificationType::McpServerProblem
        );
        return;
    }

    // Read from the definition, so that the text names the setting as the Preferences show it.
    const std::string require_key_setting_label =
        Biz::_u8(m_app_config_interactor.item_def("mcp_server_require_key").label);
    show_notification(
        make_mcp_server_problem_header(status.failure),
        make_mcp_server_problem_text(status, require_key_setting_label)
    );
}

void McpServerStatusNotification::show_running_without_key()
{
    show_notification(
        // TRN Header of a notification. The MCP server lets AI agents control the application.
        Biz::_u8L("MCP server runs without an API key"),
        // TRN Text of a notification about the MCP server that runs without an API key.
        Biz::_u8L("Any program on this computer can control PrusaSlicer.")
    );
}

void McpServerStatusNotification::show_notification(std::string header, std::string text)
{
    PopNotificationButtonData open_preferences_button{
        // TRN Button of a notification about the MCP server.
        .text     = Biz::_u8L("Open Preferences"),
        .callback = [&navigator = m_navigator, &app_config_interactor = m_app_config_interactor]()
        {
            // As the search of the settings does, so the page with the switch is shown.
            const std::shared_ptr<const Biz::ConfigBoxObservableList> app_config_items =
                app_config_interactor.app_config_cbi().config_box_list().lock();
            for (std::size_t index = 0; index < app_config_items->size(); ++index) {
                if (app_config_items->at(index).name == "mcp_server_enabled") {
                    navigator.navigate_to_item(app_config_items->at(index).config_item);
                    break;
                }
            }

            return true;
        },
    };
    PopNotificationLayoutHeaderTextButtons layout{
        .header  = std::move(header),
        .text    = std::move(text),
        .buttons = {std::move(open_preferences_button)},
    };
    m_pop_notification_center.upsert_notification(
        PopNotificationData{
            .type    = PopNotificationType::McpServerProblem,
            .level   = PopNotificationLevel::Warning,
            .timeout = std::chrono::seconds(0),
            .layout  = std::move(layout),
        },
        PopNotification::always_equal_matcher
    );
}

} // namespace Slic3r::App::Mcp
