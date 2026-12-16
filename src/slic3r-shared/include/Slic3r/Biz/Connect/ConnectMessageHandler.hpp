#pragma once

#include "Slic3r/Biz/Platform/IMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Platform/WithListeners.hpp"
#include "Slic3r/Biz/Connect/IConnectHandlerListener.hpp"
#include "Slic3r/Biz/Network/IHttp.hpp"
#include "Slic3r/Log.hpp"

#include <optional>
#include <string>
#include <nlohmann/json_fwd.hpp>

namespace Slic3r::Biz::Preset {
class PresetInteractor;
} // namespace Slic3r::Biz::Preset

namespace Slic3r::Biz::PhysicalPrinter {
class PhysicalPrinterInteractor;
} // namespace Slic3r::Biz::PhysicalPrinter

namespace Slic3r::Biz::ConnectPrinter {
class ConnectPrinterService;
} // namespace Slic3r::Biz::ConnectPrinter

namespace Slic3r::Biz::UserAccount {
class UserAccountInteractor;
} // namespace Slic3r::Biz::UserAccount

namespace Slic3r::Biz::FileDownloader {
class FileDownloaderInteractor;
} // namespace Slic3r::Biz::FileDownloader

namespace Slic3r::Biz::Connect {

struct ConnectFileDownload
{
    std::string job_name;
    std::string file_name;
};

class ConnectMessageHandler : public WithListeners<IConnectHandlerListener>
{
public:
    ConnectMessageHandler(
        Platform::IMainThreadDispatcher& dispatcher,
        Preset::PresetInteractor& preset_interactor,
        ConnectPrinter::ConnectPrinterService& connect_printer_service,
        PhysicalPrinter::PhysicalPrinterInteractor& physical_printer_interactor,
        UserAccount::UserAccountInteractor& user_account_interactor,
        FileDownloader::FileDownloaderInteractor& file_downloader_interactor
    );

    void handle_select_printer_message(const std::string& message_json);

    /**
     * @brief Downloads the file of a REQUEST_FILE_DOWNLOAD message with the token of the account.
     * Only a file of server_url is downloaded. Returns the name of the download job in the job
     * manager and the file name the page gave when the download was started.
     */
    std::optional<ConnectFileDownload> handle_file_download_message(
        const std::string& message_json,
        const std::string& server_url
    );

    std::string uuid_for_upload();

private:
    void do_select_printer_from_connect(const std::string& uuid);

    void dispatch_error(std::string msg);

    std::string uuid_if_compatible(const std::string& printer_json);

private:
    Platform::IMainThreadDispatcher& m_dispatcher;
    Preset::PresetInteractor& m_preset_interactor;
    ConnectPrinter::ConnectPrinterService& m_connect_printer_service;
    PhysicalPrinter::PhysicalPrinterInteractor& m_physical_printer_interactor;
    UserAccount::UserAccountInteractor& m_user_account_interactor;
    FileDownloader::FileDownloaderInteractor& m_file_downloader_interactor;

    std::string m_last_printer_json;
};
} // namespace Slic3r::Biz::Connect
