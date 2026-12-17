#include "Slic3r/App/AppVersion/AppVersionNotifier.hpp"

#include "Slic3r/App/AppConfigInteractor.hpp"
#include "Slic3r/App/AppServices.hpp"
#include "Slic3r/App/OpenBrowser.hpp"
#include "Slic3r/App/PopNotification/PopNotificationCenter.hpp"
#include "Slic3r/Biz/I18N.hpp"
#include "Slic3r/Biz/Network/ServiceConfig.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/Version.hpp"

#include <fmt/format.h>

#include <chrono>
#include <exception>

namespace Slic3r::App {

using namespace std::chrono_literals;

namespace {

constexpr std::chrono::milliseconds k_first_check_delay{1min};
constexpr std::chrono::milliseconds k_check_interval{6h};
constexpr char k_job_name[]{"app_version_check"};
constexpr char k_enabled_key[]{"enable_version_check"};
constexpr char k_initialized_key[]{"initialized"};
constexpr char k_skipped_release_key[]{"skipped_app_version"};
constexpr char k_skipped_prerelease_key[]{"skipped_app_prerelease_version"};

std::string version_text(const std::optional<Semver>& version)
{
    return version ? version->to_string() : "none";
}

} // namespace

AppVersionNotifier::AppVersionNotifier(Biz::Platform::TimerQueue& timer_queue) :
    m_timer_queue(timer_queue)
{}

AppVersionNotifier::~AppVersionNotifier()
{
    m_lifetime.end();
    AppServices::instance().app_config_interactor().remove_listener<IAppConfigChangedListener>(this);
    if (m_timer_queue.is_timer_running(m_timer_id)) {
        m_timer_queue.cancel_timer(m_timer_id);
    }
    Biz::Platform::PlatformServices::instance().job_manager().cancel_job(k_job_name);
}

void AppVersionNotifier::start()
{
    AppServices::instance().app_config_interactor().add_listener<IAppConfigChangedListener>(this);
    m_timer_id = m_timer_queue.set_timer(
        k_first_check_delay,
        [this, life = m_lifetime.token()]()
        {
            if (life.expired()) {
                return;
            }
            m_timer_id = m_timer_queue.set_timer(
                k_check_interval,
                [this, life]()
                {
                    if (!life.expired()) {
                        check();
                    }
                },
                true
            );
            check();
        }
    );
}

void AppVersionNotifier::on_app_config_changed(const std::string& key)
{
    if (key != k_enabled_key && key != k_initialized_key) {
        return;
    }
    const AppConfigInteractor& app_config = AppServices::instance().app_config_interactor();
    if (app_config.get<bool>(k_enabled_key) && app_config.get<bool>(k_initialized_key)) {
        check();
    }
}

void AppVersionNotifier::check()
{
    const AppConfigInteractor& app_config = AppServices::instance().app_config_interactor();
    if (!app_config.get<bool>(k_initialized_key)) {
        SPDLOG_INFO("App version check: waiting for the welcome wizard to finish");
        return;
    }
    if (!app_config.get<bool>(k_enabled_key)) {
        SPDLOG_INFO("App version check: disabled in preferences");
        return;
    }

    Biz::Platform::JobManager::JobManager& job_manager =
        Biz::Platform::PlatformServices::instance().job_manager();
    if (job_manager.has_job(k_job_name)) {
        return;
    }

    using Biz::AppVersion::OnlineVersions;
    job_manager
        .create_job(
            k_job_name,
            [](Biz::JThread::StopToken stop_token) -> OnlineVersions
            { return Biz::AppVersion::fetch_newest_versions(stop_token); }
        )
        .on_result(
            [this, life = m_lifetime.token()](OnlineVersions online)
            {
                if (life.expired()) {
                    return;
                }
                try {
                    on_versions_fetched(online);
                } catch (const std::exception& error) {
                    SPDLOG_ERROR("App version check: handling the result failed: {}", error.what());
                }
            }
        )
        .on_exception(
            [](std::exception_ptr exception)
            {
                try {
                    std::rethrow_exception(exception);
                } catch (const std::exception& error) {
                    SPDLOG_ERROR("App version check: download failed: {}", error.what());
                } catch (...) {
                    SPDLOG_ERROR("App version check: download failed");
                }
            }
        )
        .start();
}

void AppVersionNotifier::on_versions_fetched(const Biz::AppVersion::OnlineVersions& online)
{
    const AppConfigInteractor& app_config = AppServices::instance().app_config_interactor();
    const std::optional<Biz::AppVersion::OnlineVersion> to_notify = Biz::AppVersion::version_to_notify(
        online,
        Semver(SLIC3R_VERSION),
        m_last_notified,
        app_config.get<std::string>(k_skipped_release_key),
        app_config.get<std::string>(k_skipped_prerelease_key)
    );
    SPDLOG_INFO(
        "App version check: online release {}, prerelease {}, running {}, notify: {}",
        version_text(online.release),
        version_text(online.prerelease),
        SLIC3R_VERSION,
        to_notify ? to_notify->version.to_string() : "nothing"
    );
    if (!to_notify) {
        return;
    }
    (to_notify->prerelease ? m_last_notified.prerelease : m_last_notified.release) = to_notify->version;
    show(*to_notify);
}

void AppVersionNotifier::show(const Biz::AppVersion::OnlineVersion& online)
{
    using namespace PopNotification;

    const std::string version = online.version.to_string();
    const bool prerelease     = online.prerelease;

    // TRN New version notification. {} is the version number, for example 2.9.6 or 3.0.0-alpha12.
    const std::string text = Biz::_u8L("PrusaSlicer {} is available.");

    AppServices::instance().pop_notification_center().upsert_notification(
        PopNotificationData{
            PopNotificationType::NewAppVersionAvailable,
            PopNotificationLevel::Regular,
            0s,
            PopNotificationLayoutHeaderTextButtons{
                // TRN New version notification header.
                Biz::_u8L("New version available"),
                fmt::format(fmt::runtime(text), version),
                {PopNotificationButtonData{
                     prerelease
                         // TRN New version notification button opening the GitHub releases page.
                         ? Biz::_u8L("Releases page")
                         // TRN New version notification button opening the download page.
                         : Biz::_u8L("Download page"),
                     [prerelease]()
                     {
                         const Biz::Network::ServiceConfig& config = Biz::Network::ServiceConfig::instance();
                         open_browser(OpenBrowserParams{
                             .url              = prerelease ? config.app_releases_page_url()
                                                            : config.app_download_page_url(),
                             .is_localized_url = !prerelease
                         });
                         return true;
                     }
                 },
                 PopNotificationButtonData{
                     // TRN New version notification button. The user is not told about this version again.
                     Biz::_u8L("Skip this version"),
                     [version, prerelease]()
                     {
                         AppServices::instance().app_config_interactor().set(
                             prerelease ? k_skipped_prerelease_key : k_skipped_release_key,
                             version
                         );
                         return true;
                     }
                 }}
            }
        },
        always_equal_matcher
    );
}

} // namespace Slic3r::App
