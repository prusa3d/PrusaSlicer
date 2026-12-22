#include "Slic3r/Biz/Connect/ConnectMessageHandler.hpp"

#include "Slic3r/Biz/Connect/ConnectFileDownloadRequest.hpp"
#include "Slic3r/Biz/FileDownloader/FileDownloaderInteractor.hpp"
#include "Slic3r/Biz/I18N.hpp"
#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterInteractor.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/ConnectPrinter/ConnectPrinterService.hpp"
#include "Slic3r/Biz/UserAccount/UserAccountInteractor.hpp"

#include "Slic3r/Log.hpp"
#include "nlohmann/json.hpp"
#include "jthread/JThread.hpp"

#include <chrono>
#include <optional>
#include <utility>

namespace Slic3r::Biz::Connect {

namespace {
constexpr std::chrono::seconds FILE_DOWNLOAD_TOKEN_WAIT{10};
} // namespace

ConnectMessageHandler::ConnectMessageHandler(
        Platform::IMainThreadDispatcher& dispatcher,
        Preset::PresetInteractor& preset_interactor,
        ConnectPrinter::ConnectPrinterService& connect_printer_service,
    PhysicalPrinter::PhysicalPrinterInteractor& physical_printer_interactor,
    UserAccount::UserAccountInteractor& user_account_interactor,
    FileDownloader::FileDownloaderInteractor& file_downloader_interactor
    ) :
    m_dispatcher(dispatcher),
    m_preset_interactor(preset_interactor),
    m_connect_printer_service(connect_printer_service),
    m_physical_printer_interactor(physical_printer_interactor),
    m_user_account_interactor(user_account_interactor),
    m_file_downloader_interactor(file_downloader_interactor)
{}

void ConnectMessageHandler::dispatch_error(std::string msg)
{
    m_dispatcher.dispatch_on_main_thread([this, msg = std::move(msg)]() {
        this->invoke_listeners<IConnectHandlerListener>([&msg](auto* listener) {
            listener->on_connect_handler_error(msg);
        });
    });
}

void ConnectMessageHandler::handle_select_printer_message(
    const std::string& message_json
)
{
    std::string uuid;
    try {
        nlohmann::json j = nlohmann::json::parse(message_json);
        j.at("uuid").get_to(uuid);
    } catch (const nlohmann::json::exception& e) {
        SPDLOG_ERROR("JSON parsing error: {}", e.what());
        dispatch_error("Invalid payload: Failed to parse Connect message JSON.");
        return;
    }
    if (uuid.empty()) {
        SPDLOG_ERROR("Failed to select printer from Connect: Failed to parse Connect message.");
        dispatch_error("Failed to select printer from Connect: Missing UUID.");
        return;
    }

    auto succ_fn = [this, uuid](const std::string&)
    {
        m_dispatcher.dispatch_on_main_thread([this, uuid]() {
            this->do_select_printer_from_connect(uuid);
        });
    };


    auto fail_fn = [this](const std::string& error_msg)
    {
        this->dispatch_error(error_msg);
    };

    m_connect_printer_service.fetch_printer_list(std::move(succ_fn), std::move(fail_fn));
}

void ConnectMessageHandler::do_select_printer_from_connect(const std::string& uuid)
{
    const ConnectPrinter::ConnectPrinter* printer = m_connect_printer_service.find(uuid);
    if (printer == nullptr) {
        SPDLOG_WARN("Printer with UUID {} not found in Connect printer list.", uuid);
        dispatch_error("Printer with requested UUID not found in Connect response.");
        return;
    }

    if (!m_physical_printer_interactor.select_uuid(uuid)) {
        return;
    }
    m_last_printer_json = printer->json;
}

std::optional<ConnectFileDownload> ConnectMessageHandler::handle_file_download_message(
    const std::string& message_json,
    const std::string& server_url
)
{
    std::optional<ConnectFileDownloadRequest> request =
        parse_connect_file_download_request(message_json, server_url);
    if (!request) {
        dispatch_error(_u8L("The file could not be downloaded: the page sent an invalid request."));
        return std::nullopt;
    }

    FileDownloader::FileDownloaderJobInput input;
    input.file_name     = request->name;
    input.file_url      = std::move(request->url);
    input.authorization = FileDownloader::FileDownloaderAuthorization{
        .server_url = server_url,
        .current_access_token =
            [this](JThread::StopToken stop_token)
        {
            return m_user_account_interactor.wait_for_access_token(
                FILE_DOWNLOAD_TOKEN_WAIT,
                stop_token
            );
        },
        .on_unauthorized =
            [this](const std::string& access_token)
        {
            m_dispatcher.dispatch_on_main_thread(
                [this, access_token]()
                {
                    if (!m_user_account_interactor.is_connect_local_account()) {
                        m_user_account_interactor.on_unauthorized(access_token);
                    }
                }
            );
        },
    };

    FileDownloader::FileDownloaderMultiTicket ticket;
    ticket.jobs.push_back(std::move(input));
    return ConnectFileDownload{
        .job_name  = m_file_downloader_interactor.init_multi_job(std::move(ticket)),
        .file_name = std::move(request->name),
    };
}

std::string ConnectMessageHandler::uuid_for_upload()
{
    const auto* selected = m_physical_printer_interactor.selected_physical_printer_data();
    const auto* upload = selected ? std::get_if<PhysicalPrinter::ConnectUpload>(&selected->payload) : nullptr;
    if (upload && !upload->printer_uuid.empty()) {
        const ConnectPrinter::ConnectPrinter* printer = m_connect_printer_service.find(upload->printer_uuid);
        return printer ? uuid_if_compatible(printer->json) : std::string{};
    }
    return uuid_if_compatible(m_last_printer_json);
}

std::string ConnectMessageHandler::uuid_if_compatible(const std::string& printer_json)
{
    if (printer_json.empty()) {
        return {};
    }

    try {
        nlohmann::json j = nlohmann::json::parse(printer_json);
        const auto& current_config = m_preset_interactor.current_printer_config();

        std::string j_model        = j.value("model", "");
        std::string j_base_model   = j.value("base_model", "");
        uint8_t j_tool_count       = j.value("tool_count", static_cast<uint8_t>(0));
        size_t j_tools_array_size  = j.contains("tools") ? j["tools"].size() : 0;

        if (current_config.model.model == j_model
            && current_config.model.base_model == j_base_model
            && current_config.tool_count == j_tool_count
            && current_config.material_slot_count() == j_tools_array_size)
        {
            return j.value("uuid", "");
        }
    } catch (const nlohmann::json::exception& e) {
        SPDLOG_ERROR("Failed to parse printer json: {}", e.what());
    }

    return {};
}

} // namespace Slic3r::Biz::Connect
