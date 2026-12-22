#pragma once

#include "Slic3r/App/AccountServiceSwitcher.hpp"
#include "Slic3r/App/Platform/WX/WXRenderCanvas.hpp"
#include <memory>
#include <vector>

#include <boost/filesystem/path.hpp>
#include <wx/wx.h>

#include <Slic3r/Domain/Workbench.hpp>
#include <Slic3r/Domain/Bed.hpp>
#include <Slic3r/App/Plater/PlaterRenderModule.hpp>
#include <Slic3r/App/Preview/PreviewRenderModule.hpp>
#include <Slic3r/App/Init.hpp>

#include <Slic3r/Biz/ProjectInteractor.hpp>
#include <Slic3r/Biz/Preset/IO/BundlePaths.hpp>
#include <Slic3r/App/LoadingRenderModule.hpp>
#include <Slic3r/App/Mcp/McpServerController.hpp>
#include <Slic3r/App/Navigator.hpp>
#include <Slic3r/App/PrusaLinkStorageListener.hpp>
#include <Slic3r/App/Plater/ThumbnailImageGenerator.hpp>
#include <Slic3r/App/ThumbnailStore.hpp>
#include <Slic3r/App/ThumbnailStoreUpdater.hpp>
#include <Slic3r/App/Undo/Store.hpp>
#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/App/AppConfigInteractor.hpp"
#include "Slic3r/App/AppVersion/AppVersionNotifier.hpp"

#include "SplashScreen.hpp"

#include <wx/weakref.h>

namespace Slic3r::App::Desktop {
class MainFrame;
class IMouse3DBackend;
namespace Testing {
class TestMode;
class TestDialogs;
class ModalHook;
}

class DesktopApp : public wxApp
{
public:
    bool OnInit() override;
    ~DesktopApp();

    void set_init_params(const InitParams& init_params)
    {
        m_init_params = init_params;
    }

    /**
     * @brief On Windows, accepting message from other instance must be done in wxApp implementation.
     * See register_win32_device_notification_event()
     */
    void handle_app_instance_message(const std::string& message);

    void handle_HID_device_detached_event(const std::string& message);
    void handle_HID_device_attached_event(const std::string& message);
    void handle_volumes_changed_event();

#ifdef WIN32
    int FilterEvent(wxEvent& event) override;
#endif

#ifdef __APPLE__
    void MacOpenURL(const wxString& url) override;
    void MacOpenFiles(const wxArrayString& file_names) override;
#endif /* __APPLE */

private:
#ifdef __APPLE__
    /**
     * @brief Opens the files received by MacOpenFiles() since the last call, like a drop on the
     * main frame would. Does nothing until finish_init() is done.
     */
    void open_pending_files();
#endif /* __APPLE__ */

    void init_translations();
    void handle_previous_crash_recovery(AppConfigInteractor& app_config);

    /**
     * @brief Loads the presets and brings up everything built on top of them.
     *
     * Deliberately not part of OnInit: it must not run before the preset updater has confirmed that
     * the presets installed on this computer can be used with this build.
     */
    void finish_init();

    void on_preset_updater_forced_state(bool has_forced);

    std::unique_ptr<wxGLContext> m_gl_context; // do NOT change order of this attribute
    std::unique_ptr<Biz::ProjectInteractor> m_project_interactor;
    std::unique_ptr<AccountServiceSwitcher> m_account_service_switcher;

    MainFrame* m_main_frame{nullptr};
    std::unique_ptr<LoadingRenderModule> m_loading_module;
    std::unique_ptr<Plater::PlaterRenderModule> m_plater_module;
    std::unique_ptr<Preview::PreviewRenderModule> m_preview_module;
    Domain::Workbench m_workbench;
    InitParams m_init_params;
    std::unique_ptr<PrintHost::PrusaLinkStorageListener> m_prusalink_storage_listener;
    std::unique_ptr<IMouse3DBackend> m_mouse_3d_backend;
    std::unique_ptr<Testing::TestMode> m_test_mode;
    std::shared_ptr<Testing::TestDialogs> m_test_dialogs;
    std::unique_ptr<Testing::ModalHook> m_modal_hook;
    std::unique_ptr<Mcp::McpServerController> m_mcp_server_controller;
    std::unique_ptr<AppVersionNotifier> m_app_version_notifier;

    std::shared_ptr<Plater::ThumbnailImageGenerator> m_thumbnail_image_generator;
    std::shared_ptr<App::ThumbnailStore> m_thumbnail_store;
    std::shared_ptr<App::ThumbnailStoreUpdater> m_thumbnail_store_updater;
    std::shared_ptr<ProjectSaver> m_project_saver;
    Undo::Store* m_undo_store{nullptr};

    Biz::Preset::IO::BundlePaths m_bundle_paths;
    wxWeakRef<SplashScreen> m_splash_screen;
    bool m_init_completed{false};
#ifdef __APPLE__
    // Set at the very end of finish_init(), unlike m_init_completed, which is set at its start.
    bool m_ready_for_files{false};
    std::vector<boost::filesystem::path> m_pending_files;
#endif /* __APPLE__ */
};

} // namespace Slic3r::App::Desktop
