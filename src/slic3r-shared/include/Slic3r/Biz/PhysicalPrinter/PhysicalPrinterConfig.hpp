#pragma once

#include "Slic3r/Domain/ConfigPhysical.hpp"
#include "Slic3r/Domain/Preset/HwConfig.hpp"
#include "Slic3r/Biz/ConnectPrinter/ConnectPrinter.hpp"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace Slic3r::Domain::Preset {
struct SelectedPreset;
} // namespace Slic3r::Domain::Preset

namespace Slic3r::Biz::PhysicalPrinter {

/**
 * @brief Which Prusa Connect upload API the print host speaks.
 *
 * SlicerRest is the cloud: file records of an organization and the printer queue. Legacy is
 * the team uploads API, the only one Prusa Connect Local serves.
 */
enum class ConnectUploadApi
{
    SlicerRest,
    Legacy
};

/** @brief Material a Connect printer reports for a material slot, empty fields when unknown. */
struct LoadedMaterial
{
    std::string type;
    std::string matdb_uuid;
    std::string color; ///< "#RRGGBB"

    bool operator==(const LoadedMaterial&) const = default;
};

/** @brief Whether a selection in the slicer matches what a Connect printer reports. */
enum class ConnectMatch
{
    None, ///< The printer reports nothing to compare with.
    Match,
    Mismatch
};

struct ConnectUpload
{
    ConnectUploadApi api{ConnectUploadApi::SlicerRest};
    /** @brief Required by ConnectUploadApi::SlicerRest. */
    std::string organization_id;
    /** @brief Required by ConnectUploadApi::Legacy. */
    std::string team_id;
    std::string printer_uuid;
    std::string access_token; // needs to be filled before upload
    /**
     * @brief The account's token at the time of a request, called on the upload thread. An
     * upload can outlast the token it started with. Without it, or when it has none,
     * access_token is used.
     */
    std::function<std::string()> current_access_token;
    /**
     * @brief Where a file record is created (POST) and, with its id appended, finished (PATCH).
     * Required by ConnectUploadApi::SlicerRest. The URLs are those of the service the upload
     * was started with, whatever the app switches to meanwhile.
     */
    std::string files_url;
    /**
     * @brief Where an uploaded file is sent to the printer or its queue (POST). Required by
     * ConnectUploadApi::SlicerRest.
     */
    std::string queue_url;
    /** @brief The page of the printer in the Connect web app, empty when there is none. */
    std::string printer_page_url;
    /**
     * @brief Called (on the upload thread) with the token the server refused (HTTP 401).
     */
    std::function<void(const std::string& access_token)> on_unauthorized;
    ConnectPrinter::ConnectPrinterState state{ConnectPrinter::ConnectPrinterState::Unknown};
    /** @brief Material loaded in each material slot. */
    std::vector<LoadedMaterial> loaded_materials;

    std::string bearer_token() const
    {
        if (current_access_token) {
            std::string token = current_access_token();
            if (!token.empty()) {
                return token;
            }
        }
        return access_token;
    }

    void report_unauthorized(unsigned status, const std::string& refused_token) const
    {
        if (status == 401 && on_unauthorized) {
            on_unauthorized(refused_token);
        }
    }
};

struct PrinterUpload
{
    Domain::PrintHostType type;
    std::string api_key;
    std::string username;
    std::string password;
    std::string ca_file;
    std::string port;
    Domain::PrintHostAuthType auth_type{Domain::PrintHostAuthType::None};
    bool ssl_revoke_best_effort{false};
};

struct FileSystemExport
{
    bool prefer_removable;
};

struct PhysicalPrinterConfig
{
    std::variant<FileSystemExport, ConnectUpload, PrinterUpload> payload;
    std::string host;
    std::string name;
    std::string uuid;
    std::optional<Domain::Preset::HwPrinterConfig> hw_config;
    /// Created for a project loaded from 3mf, never stored nor editable.
    bool is_runtime{false};
};

/// Name for the UI, marks runtime printers.
std::string ui_name(const PhysicalPrinterConfig& printer);

bool is_connect_printer(const PhysicalPrinterConfig& printer);

/**
 * @brief Load external hw config from Connect JSON
 * @param json Connect JSON describing the printer
 * @return External hw config (containing only info available in Connect JSON).
 */
std::optional<Domain::Preset::HwPrinterConfig> hw_config_from_connect_json(std::string_view json);

/// @brief Materials loaded in the first @p slot_count material slots according to Connect JSON.
std::vector<LoadedMaterial>
loaded_materials_from_connect_json(std::string_view json, size_t slot_count);

/// @return Material the printer reports for the slot, empty for other than Connect printers.
LoadedMaterial loaded_material(const PhysicalPrinterConfig* printer, size_t slot_index);

/// @brief Compares the material selected for the slot with the one the printer reports: by
/// MatDb uuid when the printer reports one, by material type otherwise.
ConnectMatch material_match(
    const PhysicalPrinterConfig* printer,
    const Domain::Preset::SelectedPreset& preset,
    size_t slot_index
);

/// @return Id of the nozzle the printer reports for the tool, empty for other than Connect
/// printers.
std::string reported_nozzle(const PhysicalPrinterConfig* printer, size_t tool_index);

/// @brief Compares the nozzle selected for the tool with the one the printer reports.
ConnectMatch nozzle_match(
    const PhysicalPrinterConfig* printer,
    const Domain::Preset::SelectedPreset& preset,
    size_t tool_index
);

/// Connect printer whose data did not resolve to a known printer model, so it is unknown which
/// logical printer preset belongs to it.
bool has_unresolved_model(const PhysicalPrinterConfig& printer);

std::string physical_printer_type_to_string(const PhysicalPrinterConfig& data);

/// @param compare_tools False to accept a printer that differs only in nozzles.
bool is_physical_printer_compatible(
    const PhysicalPrinterConfig& physical_config,
    const Domain::Preset::HwPrinterConfig& hw_config,
    bool compare_tools = true
);

} // namespace Slic3r::Biz::PhysicalPrinter
