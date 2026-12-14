#include "Slic3r/App/AppServices.hpp"

#include "Slic3r/App/PopNotification/PopNotificationCenter.hpp"
#include "Slic3r/App/IDialogManager.hpp"
#include "Slic3r/App/Platform/IFileExplorerHandler.hpp"
#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/App/AppConfigInteractor.hpp"
#include "Slic3r/App/PresetUpdater/PresetUpdaterController.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/App/Theme.hpp"
#include "Slic3r/App/Mouse3D/Mouse3DController.hpp"
#include "Slic3r/App/Mcp/McpServerStatus.hpp"
#include "Slic3r/Biz/Network/ServerTrustStore.hpp"

#include <utility>

namespace Slic3r::App {

AppServices& AppServices::instance()
{
    static AppServices instance;
    return instance;
}

AppServices::AppServices() :
    m_server_trust_store(std::make_unique<Biz::Network::ServerTrustStore>())
{}

AppServices::~AppServices() = default;

Biz::Network::ServerTrustStore& AppServices::server_trust_store() const
{
    return *m_server_trust_store;
}

void AppServices::set_account_service_switcher(AccountServiceSwitcher* switcher)
{
    m_account_service_switcher = switcher;
}

AccountServiceSwitcher& AppServices::account_service_switcher() const
{
    ASSERT(m_account_service_switcher != nullptr);
    return *m_account_service_switcher;
}

void AppServices::set_pop_notification_center(
    std::unique_ptr<PopNotification::PopNotificationCenter>&& ptr
)
{
    m_pop_notification_center = std::move(ptr);
}

void AppServices::set_dialog_manager(std::unique_ptr<IDialogManager>&& manager)
{
    m_dialog_manager = std::move(manager);
}

void AppServices::set_navigator(std::unique_ptr<Navigator>&& navigator)
{
    m_navigator = std::move(navigator);
}


void AppServices::set_file_explorer_handler(
    std::unique_ptr<Platform::IFileExplorerHandler>&& handler
)
{
    m_file_explorer_handler = std::move(handler);
}

void AppServices::set_app_config(std::unique_ptr<AppConfig>&& app_config)
{
    m_app_config = std::move(app_config);
    ASSERT(m_app_config != nullptr);
    m_app_config_interactor = std::make_unique<AppConfigInteractor>();
    m_app_config->bind(*m_app_config_interactor);
}

void AppServices::set_preset_updater_controller(
    std::unique_ptr<PresetUpdater::PresetUpdaterController>&& controller
)
{
    m_preset_updater_controller = std::move(controller);
}

void AppServices::set_theme(std::unique_ptr<Theme>&& theme)
{
    m_theme = std::move(theme);
}

void AppServices::set_mouse_3d_controller(std::unique_ptr<Mouse3D::Mouse3DController>&& controller)
{
    m_mouse_3d_controller = std::move(controller);
}

void AppServices::set_mcp_server_status_model(std::unique_ptr<Mcp::McpServerStatusModel>&& model)
{
    m_mcp_server_status_model = std::move(model);
}

PopNotification::PopNotificationCenter& AppServices::pop_notification_center() const
{
    ASSERT(m_pop_notification_center != nullptr);
    return *m_pop_notification_center;
}

IDialogManager& AppServices::dialog_manager() const
{
    ASSERT(m_dialog_manager != nullptr);
    return *m_dialog_manager;
}

Navigator& AppServices::navigator() const
{
    ASSERT(m_navigator != nullptr);
    return *m_navigator;
}


Platform::IFileExplorerHandler& AppServices::file_explorer_handler() const
{
    ASSERT(m_file_explorer_handler != nullptr);
    return *m_file_explorer_handler;
}

AppConfigInteractor& AppServices::app_config_interactor() const
{
    ASSERT(m_app_config_interactor != nullptr);
    return *m_app_config_interactor;
}

PresetUpdater::PresetUpdaterController& AppServices::preset_updater_controller() const
{
    ASSERT(m_preset_updater_controller != nullptr);
    return *m_preset_updater_controller;
}

bool AppServices::has_preset_updater_controller() const
{
    return m_preset_updater_controller != nullptr;
}

Theme& AppServices::theme() const
{
    ASSERT(m_theme);
    return *m_theme;
}

Mouse3D::Mouse3DController& AppServices::mouse_3d_controller() const
{
    ASSERT(m_mouse_3d_controller != nullptr);
    return *m_mouse_3d_controller;
}

bool AppServices::has_mouse_3d_controller() const
{
    return m_mouse_3d_controller != nullptr;
}

Mcp::McpServerStatusModel& AppServices::mcp_server_status_model() const
{
    ASSERT(m_mcp_server_status_model != nullptr);
    return *m_mcp_server_status_model;
}

} // namespace Slic3r::App
