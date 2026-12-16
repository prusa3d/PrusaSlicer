#pragma once

#include "Slic3r/Semver.hpp"
#include "jthread/JThread.hpp"

#include <optional>
#include <string>

namespace Slic3r::Biz::AppVersion {

struct OnlineVersion
{
    Semver version;
    bool prerelease{false};
};

struct OnlineVersions
{
    std::optional<Semver> release;
    std::optional<Semver> prerelease;
};

/**
 * @brief Highest full release and highest prerelease of the "releases" list of the JSON
 * version file, see specs/app_releases. Entries and fields that are not understood are skipped.
 */
OnlineVersions newest_versions(const std::string& version_file);

/**
 * @brief Blocking download of the version file. Both versions are empty on any failure.
 */
OnlineVersions fetch_newest_versions(JThread::StopToken stop_token);

/**
 * @brief Whether a version of one kind, full release or prerelease, is news for the user.
 * @param skipped Version of that kind the user chose to skip; empty or invalid is ignored.
 */
bool should_notify(
    const Semver& online,
    const Semver& current,
    const std::optional<Semver>& last_notified,
    const std::string& skipped
);

/**
 * @brief Version to tell the user about. A full release newer than the running version comes
 * first; the prerelease is offered once that release is installed or skipped.
 * @param last_notified Versions already shown since the application started.
 * @param skipped_release Full release the user chose to skip; empty or invalid is ignored.
 * @param skipped_prerelease Prerelease the user chose to skip; empty or invalid is ignored.
 */
std::optional<OnlineVersion> version_to_notify(
    const OnlineVersions& online,
    const Semver& current,
    const OnlineVersions& last_notified,
    const std::string& skipped_release,
    const std::string& skipped_prerelease
);

} // namespace Slic3r::Biz::AppVersion
