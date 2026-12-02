#include "Slic3r/Biz/AppVersion/AppVersionCheck.hpp"

#include "Slic3r/Biz/Network/IHttp.hpp"
#include "Slic3r/Biz/Network/ServiceConfig.hpp"
#include "Slic3r/Log.hpp"

#include <nlohmann/json.hpp>

namespace Slic3r::Biz::AppVersion {

namespace {

constexpr size_t k_version_file_size_limit{16 * 1024};
constexpr long k_download_timeout_seconds{30};

bool is_prerelease(const Semver& version)
{
    const char* prerelease = version.prerelease();
    return prerelease != nullptr && *prerelease != '\0';
}

std::optional<Semver> release_version(const nlohmann::json& release)
{
    if (!release.is_object()) {
        return std::nullopt;
    }
    const auto version_item = release.find("version");
    if (version_item == release.end() || !version_item->is_string()) {
        return std::nullopt;
    }
    const std::string& text = version_item->get_ref<const std::string&>();
    const boost::optional<Semver> version = Semver::parse(text);
    if (!version) {
        SPDLOG_WARN("Version file has an invalid version: {}", text);
        return std::nullopt;
    }
    return *version;
}

bool is_skipped(const Semver& version, const std::string& skipped)
{
    const boost::optional<Semver> skipped_version = Semver::parse(skipped);
    return skipped_version && version <= *skipped_version;
}

} // namespace

OnlineVersions newest_versions(const std::string& version_file)
{
    OnlineVersions newest;

    const nlohmann::json root = nlohmann::json::parse(version_file, nullptr, false);
    if (!root.is_object()) {
        SPDLOG_ERROR("Version file is not a JSON object");
        return newest;
    }
    const auto releases = root.find("releases");
    if (releases == root.end() || !releases->is_array()) {
        SPDLOG_ERROR("Version file has no list of releases");
        return newest;
    }

    for (const nlohmann::json& release : *releases) {
        const std::optional<Semver> version = release_version(release);
        if (!version) {
            continue;
        }
        std::optional<Semver>& highest = is_prerelease(*version) ? newest.prerelease : newest.release;
        if (!highest || *highest < *version) {
            highest = version;
        }
    }
    return newest;
}

OnlineVersions fetch_newest_versions(JThread::StopToken stop_token)
{
    OnlineVersions result;

    std::unique_ptr<Network::IHttp> http = Network::IHttp::create(
        Network::IHttp::RequestMethod::Get,
        Network::ServiceConfig::instance().app_version_url(),
        [](Network::IHttp::Retry, bool&) {}
    );
    http->size_limit(k_version_file_size_limit);
    http->timeout_total(k_download_timeout_seconds);
    http->on_complete([&result](std::string body, unsigned) { result = newest_versions(body); });
    http->on_error(
        [](std::string, std::string error, unsigned status)
        { SPDLOG_ERROR("Downloading the version file failed. Status: {}, Error: {}", status, error); }
    );
    http->on_progress([&stop_token](Network::IHttp::Progress, bool& cancel)
                      { cancel = stop_token.stop_requested(); });
    http->perform_sync();

    return result;
}

bool should_notify(
    const Semver& online,
    const Semver& current,
    const std::optional<Semver>& last_notified,
    const std::string& skipped
)
{
    if (online <= current || is_skipped(online, skipped)) {
        return false;
    }
    return !last_notified || *last_notified < online;
}

std::optional<OnlineVersion> version_to_notify(
    const OnlineVersions& online,
    const Semver& current,
    const OnlineVersions& last_notified,
    const std::string& skipped_release,
    const std::string& skipped_prerelease
)
{
    if (online.release && current < *online.release && !is_skipped(*online.release, skipped_release)) {
        if (last_notified.release && *online.release <= *last_notified.release) {
            return std::nullopt;
        }
        return OnlineVersion{*online.release, false};
    }

    if (!online.prerelease || (online.release && *online.prerelease <= *online.release)) {
        return std::nullopt;
    }
    if (!should_notify(*online.prerelease, current, last_notified.prerelease, skipped_prerelease)) {
        return std::nullopt;
    }
    return OnlineVersion{*online.prerelease, true};
}

} // namespace Slic3r::Biz::AppVersion
