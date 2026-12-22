#pragma once

#include "Slic3r/App/IAppConfigChangedListener.hpp"
#include "Slic3r/Biz/AppVersion/AppVersionCheck.hpp"
#include "Slic3r/Biz/Lifetime.hpp"
#include "Slic3r/Biz/Platform/TimerQueue.hpp"

#include <string>

namespace Slic3r::App {

class AppVersionNotifier : public IAppConfigChangedListener
{
public:
    explicit AppVersionNotifier(Biz::Platform::TimerQueue& timer_queue);
    ~AppVersionNotifier() override;

    AppVersionNotifier(const AppVersionNotifier&)            = delete;
    AppVersionNotifier& operator=(const AppVersionNotifier&) = delete;

    /**
     * @brief Checks shortly after the call, then periodically and whenever the check gets
     * allowed: enabled in preferences and the welcome wizard finished.
     */
    void start();

    void on_app_config_changed(const std::string& key) override;

private:
    void check();
    void on_versions_fetched(const Biz::AppVersion::OnlineVersions& online);
    void show(const Biz::AppVersion::OnlineVersion& online);

    Biz::Platform::TimerQueue& m_timer_queue;
    Biz::Platform::TimerQueue::TimerID m_timer_id;
    Biz::AppVersion::OnlineVersions m_last_notified;
    Biz::Lifetime m_lifetime;
};

} // namespace Slic3r::App
