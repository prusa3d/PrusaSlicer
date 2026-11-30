#pragma once

#include <boost/filesystem/path.hpp>
#include <jthread/JThread.hpp>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Slic3r::Biz::FileDownloader {


struct FileDownloaderTag
{
    virtual  ~FileDownloaderTag() = default;
};

using FileDownloaderTagPtr = std::shared_ptr<FileDownloaderTag>;

// TODO: move outside file dowloader
struct PrintablesFileDownloaderTag : FileDownloaderTag
{
    bool new_project{false};
};

struct PluginFileDownloaderTag : FileDownloaderTag
{
    std::string plugin_id;
    std::string version;
};

struct FileDownloaderJobProgressPayload
{
    size_t download_id;
    std::string filename;
    std::string project_url;
    size_t load_count;
    boost::filesystem::path final_path;
    size_t total_files;
    FileDownloaderTagPtr tag;
};

/**
 * @brief Makes a download send the token of an account. Only a file URL of server_url gets the
 * token, any other is refused. Both functions are called on the job thread.
 */
struct FileDownloaderAuthorization
{
    std::string server_url;
    std::function<std::string(JThread::StopToken)> current_access_token;
    std::function<void(const std::string& access_token)> on_unauthorized;

    std::string bearer_token(JThread::StopToken stop_token) const
    {
        return current_access_token ? current_access_token(stop_token) : std::string();
    }

    void report_unauthorized(unsigned status, const std::string& refused_token) const
    {
        if (status == 401 && on_unauthorized) {
            on_unauthorized(refused_token);
        }
    }
};

struct FileDownloaderJobInput
{
    std::string file_name;
    std::string file_url;
    std::string project_name;
    std::string project_url;
    std::string image_url;
    size_t load_count {0};
    std::optional<FileDownloaderAuthorization> authorization;

    FileDownloaderJobInput() = default; 
    ~FileDownloaderJobInput() = default;
    FileDownloaderJobInput(const FileDownloaderJobInput& other) = default; 
    FileDownloaderJobInput& operator=(const FileDownloaderJobInput& other) = default;
    FileDownloaderJobInput(FileDownloaderJobInput&& other) = default;
    FileDownloaderJobInput& operator=(FileDownloaderJobInput&& other) = default;
};

struct FileDownloaderMultiTicket
{
    std::vector<FileDownloaderJobInput> jobs;
    FileDownloaderTagPtr tag;
};

struct FileDownloaderJobData
{
    // Input
    FileDownloaderJobInput input_data;
    const size_t id;
    boost::filesystem::path dest_folder;
    double percent_from;
    double percent_to;
    size_t total_files;
    FileDownloaderTagPtr tag;
    // Runtime
    boost::filesystem::path tmp_path;
    size_t written{0};
    size_t absolute_size{0};
    bool stopped{false};
    bool paused{false};
    bool finished{false};
};

struct MultiFileDownloaderJobData
{
    std::vector<FileDownloaderJobData> data;
    FileDownloaderTagPtr tag;
};

} // namespace Slic3r::Biz::FileDownloader