#pragma once

#include "Slic3r/Biz/PresetUpdater/PresetUpdaterReconfigurationList.hpp"

#include <vector>
#include <string>
#include <string_view>
#include <map>
#include <set>

#include <boost/filesystem/path.hpp>
#include <tl/expected.hpp>

namespace Slic3r::Biz::PresetUpdater {

class PresetUpdaterIndex;
class PresetUpdaterProcessStatus;
class AbstractPresetUpdaterRepository;
typedef std::vector<const AbstractPresetUpdaterRepository*> SharedRepositoryVector;

/**
 * @brief Refuses a name that may not be used as one directory or file name.
 *
 * Every repository id, vendor id, version and local repository uuid passes through here before
 * a path is built from it.
 *
 * @param reason what the path built from the name is used for, added to the exception text.
 * @throws Slic3r::InvalidArgument if the name fails Utils::is_safe_path_component().
 */
void require_safe_path_component(std::string_view name, std::string_view reason);

boost::filesystem::path local_repositories_root();
boost::filesystem::path local_repository_dir(const std::string& uuid);
boost::filesystem::path update_sync_root();
boost::filesystem::path update_sync_repo_path(const std::string& repo_id);
boost::filesystem::path update_sync_index_path(
    const std::string& repo_id,
    const std::string& vendor_id
);
boost::filesystem::path resources_repo_path(const std::string& repo_id);
boost::filesystem::path local_presets_path();
boost::filesystem::path local_repo_path(const std::string& repo_id);
boost::filesystem::path local_vendor_path(
    const std::string& repo_id,
    const std::string& vendor_id,
    const std::string& suffix = ""
);

using FileOpResult = tl::expected<void, std::string>;

FileOpResult safe_move(const boost::filesystem::path& source, const boost::filesystem::path& target);

/**
 * Whether a relative path taken from an archive entry stays inside the directory it is appended
 * to, i.e. it is neither absolute nor rooted (e.g. "/a", "C:a", "\\a" on Windows) and contains
 * no ".." component. Check the same fs::path object that is then appended to the destination.
 */
bool stays_inside_destination(const boost::filesystem::path& entry_path);

bool copy_file_wrapper(
    const boost::filesystem::path& source,
    const boost::filesystem::path& target,
    PresetUpdaterProcessStatus* process_status
);

std::vector<PresetUpdaterIndex> load_vendors_db(const boost::filesystem::path& archive_path);
std::map<std::string, std::string> read_version_manifest(
    const boost::filesystem::path& path,
    PresetUpdaterProcessStatus* process_status
);

/**
 * @param known_repo_ids ids of every repository in the manifest, selected or not. Installed
 * presets whose source is not among them cannot be reconfigured and are skipped.
 */
PresetUpdaterReconfigurationList check_forced_reconfigurations(
    const std::set<std::string>& known_repo_ids,
    PresetUpdaterProcessStatus* process_status
);
PresetUpdaterReconfigurationList check_reconfigurations(
    const SharedRepositoryVector& repos,
    PresetUpdaterProcessStatus* process_status
);

/**
 * @param repos the sources the reconfigurations came from. Vendor data is downloaded here rather
 * than during a check, so a reconfiguration whose source is gone cannot be performed.
 * @param online_allowed when false, only what is already on this computer can be installed.
 */
void perform_reconfigurations(
    const PresetUpdaterReconfigurationList& reconfigurations,
    ReconfigurationType types_to_perform,
    const SharedRepositoryVector& repos,
    bool online_allowed,
    PresetUpdaterProcessStatus* process_status
);

void cleanup_update_sync(PresetUpdaterProcessStatus* process_status);

} // namespace Slic3r::Biz::PresetUpdater
