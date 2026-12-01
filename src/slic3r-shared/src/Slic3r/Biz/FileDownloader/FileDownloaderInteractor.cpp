#include "Slic3r/Biz/FileDownloader/FileDownloaderInteractor.hpp"

#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/IAppConfigProvider.hpp"
#include "Slic3r/Biz/AppInstance/AppInstanceUtils.hpp"
#include "Slic3r/Biz/Network/IHttp.hpp"
#include "Slic3r/Biz/Network/Url.hpp"
#include "Slic3r/Log.hpp"
#include <fmt/format.h>

#include <string_view>
#include <boost/filesystem.hpp>
#include <boost/system/error_code.hpp>

namespace Slic3r::Biz::FileDownloader {

#ifndef NDEBUG
constexpr bool debug{true};
#else
constexpr bool debug{false};
#endif

namespace {
bool is_any_subdomain(const std::string& url, const std::vector<std::string>& subdomains)
{
    for (const std::string& sub : subdomains) {
        if (Network::IHttp::is_subdomain(url, sub))
            return true;
    }
    return false;
}

std::string filename_from_url(const std::string& url)
{
    std::string url_plain = std::string(url.begin(), std::find_if(url.begin(), url.end(), [](char c) { return c == '?' || c == '#'; }));
    size_t slash          = url_plain.find_last_of("/");
    if (slash == std::string::npos)
        return std::string();
    return std::string(url_plain.begin() + slash + 1, url_plain.end());
}

bool validate_and_complete_input(FileDownloaderJobInput& input)
{
    const std::string& escaped_url = input.file_url;
    const bool authorized          = input.authorization.has_value();

    if (authorized
        && !Network::url_belongs_to_server(escaped_url, input.authorization->server_url))
    {
        SPDLOG_ERROR(
            "Download won't start. Download URL doesn't belong to the server of its authorization : {}",
            Network::url_without_query(escaped_url)
        );
        return {};
    }

    constexpr std::string_view prefix = "https://";
    if (
         !authorized
         && !escaped_url.starts_with(prefix)
#if !defined(NDEBUG) || defined(SLIC3R_ALLOW_LOCALHOST_SERVICES)
         && !escaped_url.starts_with("http://localhost")
#endif
     )
    {
        std::string msg = fmt::format(
            "Download won't start. Download URL isn't secure (https) : {}",
            escaped_url
        );
        SPDLOG_ERROR("{}", msg);
        return {};
    }

    // subdomain check
    if (!authorized && !is_any_subdomain(
            escaped_url,
            {
                "prusa.com",
                "prusa3d.com",
                "prusa.cz",
                "prusa3d.cz",
                "prusa3d.dev",
                "printables.com",
                "testprusaverse.com",
                "thingiverse.com",
                "cults3d.com",
#if !defined(NDEBUG) || defined(SLIC3R_ALLOW_LOCALHOST_SERVICES)
                "localhost",
#endif
            }
        ))
    {
        std::string msg = fmt::format(
            "Download won't start. Download URL doesn't point to allowed subdomains : {}",
            escaped_url
        );
        SPDLOG_ERROR("{}", msg);
        // TODO: dispatch msg to notification
        return {};
    }

    if (input.file_name.empty()) {
        input.file_name = filename_from_url(escaped_url);
    }

    return true;
}

} // namespace

void FileDownloaderInteractor::download_files_prusaslicer_url(
    const std::vector<std::string>& files_url, const FileDownloaderTagPtr& tag
)
{
    FileDownloaderMultiTicket ticket;

    for (const std::string& full_url : files_url) {
        std::string escaped_url            = Network::IHttp::unescape_string(full_url);
        constexpr std::string_view prefix1 = "prusaslicer://open?file=";
        constexpr std::string_view prefix2 = "prusaslicer://open/?file=";

        if (escaped_url.starts_with(prefix1)) {
            escaped_url = escaped_url.substr(prefix1.length());
        } else if (escaped_url.starts_with(prefix2)) {
            escaped_url = escaped_url.substr(prefix2.length());
        } else {
            SPDLOG_ERROR("Could not start download due to wrong URL: {}", AppInstance::redact_app_urls(full_url));
            return;
        }
        FileDownloaderJobInput input;
        input.file_url = escaped_url;
        input.load_count = 0;
        init_download_job(std::move(input), tag);
    }
}

void FileDownloaderInteractor::
    init_download_job(FileDownloaderJobInput input_data, FileDownloaderTagPtr tag)
{
    if (!validate_and_complete_input(input_data)) {
        return;
    }

    boost::filesystem::path dest_directory = Platform::PlatformServices::instance().app_config_provider().download_dir();
    FileDownloaderJobData data{
        std::move(input_data),
        get_next_id(),
        std::move(dest_directory),
        0.0, 
        1.0,
        1,
        tag
    };

    Platform::JobManager::JobManager& job_manager =
        Platform::PlatformServices::instance().job_manager();
    job_manager.create_job("file_download" + std::to_string(data.id), perform_job, std::move(data))
        .on_result(
            [this, tag](FileDownloaderJobData job_data)
            {
                if (!job_data.finished) {
                    return;
                }

                std::vector<boost::filesystem::path> paths;
                for (size_t i = 0; i < job_data.input_data.load_count; i++) {
                    paths.emplace_back(job_data.dest_folder / job_data.input_data.file_name);
                }
                if (!paths.empty()) {
                    invoke_listeners<IFileDownloaderListener>(
                        [paths, tag](auto* listener) { listener->on_files_downloaded(paths, tag); }
                    );
                }
            }
        )
        .on_exception(
            [](const std::exception_ptr& exception)
            {
                try {
                    std::rethrow_exception(exception);
                } catch (const FileDownloadFailed& e) {
                   SPDLOG_WARN("File Download Failed exception thrown: {}", e.what());
                } catch (...) {
                    throw(exception);
                }
            }
        )
        .start();
        
}

std::string FileDownloaderInteractor::init_multi_job(FileDownloaderMultiTicket ticket)
{
    size_t id = get_next_id();
    const std::string job_name = "file_download" + std::to_string(id);
    auto peform_job_wrapper = [id, ticket](
                                  Biz::JThread::StopToken stop_token,
                                  Biz::Platform::IMainThreadDispatcher& dis,
                                  Biz::Platform::JobManager::ProgressTracker job_progress
                              ) -> MultiFileDownloaderJobData
    {
        MultiFileDownloaderJobData results;
        results.tag = ticket.tag;

        for (size_t i = 0; i < ticket.jobs.size(); i++)
        {
            FileDownloaderJobInput input_data{ ticket.jobs[i]};
            if (!validate_and_complete_input(input_data)) {
                return {};
            }

            boost::filesystem::path dest_directory = Platform::PlatformServices::instance().app_config_provider().download_dir();

            double percent_chunk = 1.0 / ticket.jobs.size();
            FileDownloaderJobData data{
                std::move(input_data),
                id,
                std::move(dest_directory),
                percent_chunk * i, 
                percent_chunk *(i + 1),
                ticket.jobs.size(),
                ticket.tag
            };

            results.data.emplace_back(perform_job(stop_token, dis, job_progress, std::move(data)));
        }
        return results;
    };

    Platform::JobManager::JobManager& job_manager =
        Platform::PlatformServices::instance().job_manager();
    job_manager.create_job(job_name, peform_job_wrapper)
        .on_result(
            [this](MultiFileDownloaderJobData job_data)
            {
                for (const auto& data : job_data.data) {
                    if (!data.finished) {
                        return;
                    }
                }
                std::vector<boost::filesystem::path> paths;
                for (const auto& data : job_data.data) {                    
                    for (size_t i = 0; i < data.input_data.load_count; i++) {
                        paths.emplace_back(data.dest_folder / data.input_data.file_name);
                    }
                }

                if (!paths.empty()) {
                    auto tag = job_data.tag;
                    invoke_listeners<IFileDownloaderListener>(
                        [paths, tag](auto* listener)
                        { listener->on_files_downloaded(paths, tag); }
                    );
                }
                
                
            }
        )
        .on_exception(
            [](const std::exception_ptr& exception)
            {
                try {
                    std::rethrow_exception(exception);
                } catch (const FileDownloadFailed& e) {
                   SPDLOG_WARN("File Download Failed exception thrown: {}", e.what());
                } catch (...) {
                    throw(exception);
                }
            }
        )
        .start();
    return job_name;
}
} // namespace Slic3r::Biz::FileDownloader
