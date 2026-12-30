#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterConfig.hpp"

#include "Slic3r/Biz/Algorithms/Color.hpp"
#include "Slic3r/Biz/ConnectPrinter/ConnectPrinter.hpp"
#include "Slic3r/Biz/Preset/IO/HwConfigConnectJson.hpp"
#include "Slic3r/Biz/I18N.hpp"
#include "Slic3r/Domain/Preset/SelectedPreset.hpp"

#include <fmt/format.h>
#include <nlohmann/json.hpp>

#include <algorithm>

namespace Slic3r::Biz::PhysicalPrinter {

std::string physical_printer_type_to_string(const PhysicalPrinterConfig& data)
{
    return std::visit(
        [](const auto& auth) -> std::string
        {
            using T = std::remove_cvref_t<decltype(auth)>;
            if constexpr (std::is_same_v<T, PrinterUpload>) {
                return print_host_type_to_string(auth.type);
            } else if constexpr (std::is_same_v<T, ConnectUpload>) {
                return {};
            } else {
                return {};
            }
        },
        data.payload
    );
}

std::string ui_name(const PhysicalPrinterConfig& printer)
{
    if (printer.is_runtime) {
        //TRN {} is printer name
        return fmt::format(fmt::runtime(_u8L("(From 3mf) {}")), printer.name);
    }
    return printer.name;
}

bool is_connect_printer(const PhysicalPrinterConfig& printer)
{
    return std::holds_alternative<ConnectUpload>(printer.payload);
}

std::optional<Domain::Preset::HwPrinterConfig> hw_config_from_connect_json(std::string_view json)
{
    auto result = Preset::IO::load_external_hw_config(json);
    if (!result.has_value()) {
        SPDLOG_WARN("Failed load external hw_config from json: {}", result.error());
        return std::nullopt;
    }
    return result.value();
}

std::vector<LoadedMaterial>
loaded_materials_from_connect_json(std::string_view json, size_t slot_count)
{
    const auto text = [](const nlohmann::json& material, const char* key)
    {
        const auto it = material.find(key);
        return it != material.end() && it->is_string() ? it->get<std::string>() : std::string{};
    };
    const auto color = [&text](const nlohmann::json& material)
    {
        const auto it = material.find("primary_color");
        if (it == material.end() || !it->is_object()) {
            return std::string{};
        }
        // the project settings store colors without alpha
        const std::string rgb = text(*it, "color_rgba").substr(0, 7);
        return Algorithms::Color::can_decode_color(rgb) ? rgb : std::string{};
    };

    std::vector<LoadedMaterial> materials(slot_count);
    const nlohmann::json printer = nlohmann::json::parse(json, nullptr, false);
    for (size_t slot = 0; slot < slot_count; ++slot) {
        const nlohmann::json::json_pointer path{
            "/tools/" + std::to_string(slot) + "/material_package_instance/package/material"
        };
        if (printer.contains(path) && printer[path].is_object()) {
            const nlohmann::json& material = printer[path];
            materials[slot] = {text(material, "type"), text(material, "uuid"), color(material)};
        }
    }
    return materials;
}

LoadedMaterial loaded_material(const PhysicalPrinterConfig* printer, size_t slot_index)
{
    const ConnectUpload* upload =
        printer != nullptr ? std::get_if<ConnectUpload>(&printer->payload) : nullptr;
    if (upload == nullptr || slot_index >= upload->loaded_materials.size()) {
        return {};
    }
    return upload->loaded_materials[slot_index];
}

namespace {

ConnectMatch to_match(bool matches)
{
    return matches ? ConnectMatch::Match : ConnectMatch::Mismatch;
}

} // namespace

ConnectMatch material_match(
    const PhysicalPrinterConfig* printer,
    const Domain::Preset::SelectedPreset& preset,
    size_t slot_index
)
{
    const LoadedMaterial loaded = loaded_material(printer, slot_index);
    if (slot_index >= preset.materials.size()) {
        return ConnectMatch::None;
    }
    if (!loaded.matdb_uuid.empty()) {
        return to_match(loaded.matdb_uuid == preset.material_matdb_uuid(slot_index));
    }
    if (loaded.type.empty()) {
        return ConnectMatch::None;
    }
    const auto type = preset.materials[slot_index].config_box().find("filament_type");
    return to_match(type.item && type.item->get<std::string>() == loaded.type);
}

std::string reported_nozzle(const PhysicalPrinterConfig* printer, size_t tool_index)
{
    if (printer == nullptr
        || !is_connect_printer(*printer)
        || has_unresolved_model(*printer)
        || tool_index >= printer->hw_config->tools.size())
    {
        return {};
    }
    return printer->hw_config->tools[tool_index].id;
}

ConnectMatch nozzle_match(
    const PhysicalPrinterConfig* printer,
    const Domain::Preset::SelectedPreset& preset,
    size_t tool_index
)
{
    const std::string reported = reported_nozzle(printer, tool_index);
    const auto& tools          = preset.hw_config.tools;
    if (reported.empty() || tool_index >= tools.size()) {
        return ConnectMatch::None;
    }
    return to_match(reported == tools[tool_index].id);
}

bool has_unresolved_model(const PhysicalPrinterConfig& printer)
{
    // printer_id is filled only when the external hw config was matched against the bundle
    return is_connect_printer(printer)
        && (!printer.hw_config.has_value() || printer.hw_config->printer_id.empty());
}

bool is_physical_printer_compatible(
    const PhysicalPrinterConfig& physical_config,
    const Domain::Preset::HwPrinterConfig& hw_config,
    bool compare_tools
)
{
    if (!physical_config.hw_config.has_value()) {
        return false;
    }

    const auto& phy_hw_config = physical_config.hw_config.value();
    return phy_hw_config.technology == hw_config.technology
        && phy_hw_config.model == hw_config.model
        && phy_hw_config.tool_count == hw_config.tool_count
        && (!compare_tools
            || std::ranges::equal(
                phy_hw_config.tools,
                hw_config.tools,
                {},
                &Domain::Preset::HwToolConfig::id,
                &Domain::Preset::HwToolConfig::id
            ));
}

} // namespace Slic3r::Biz::PhysicalPrinter
