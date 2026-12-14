#include "Slic3r/App/Mcp/GCodePreviewToolGroup.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <vector>

#include <magic_enum/magic_enum.hpp>

#include "BedLookup.hpp"
#include "Slic3r/Biz/FDMResultCache.hpp"
#include "Slic3r/Biz/libpgcode/Types.hpp"
#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Domain/GCodeExtrusionRole.hpp"

namespace Slic3r::App::Mcp {

using Biz::libpgcode::MoveType;
using Biz::libpgcode::MoveVertex;
using Biz::libpgcode::MoveVertices;
using Biz::libpgcode::TimeMode;
using Biz::Mcp::CallToolResult;
using Biz::Mcp::Tool;
using Biz::Mcp::ToolParameter;

namespace {

constexpr int default_layer_count = 100;
constexpr int maximum_layer_count = 500;

/**
 * @brief What the G-code of a sliced bed does in one layer.
 */
struct GCodeLayer
{
    /// The height of the layer above the bed in millimeters.
    float z{0.f};
    /// The print time of the layer in seconds, in the normal mode of the printer.
    float time{0.f};
    std::size_t tool_change_count{0};
    /// The extruders that print in the layer, the first one is 0.
    std::set<std::uint8_t> extruders;
    /// The print time of the extrusions of each role in seconds.
    std::map<Domain::GCodeExtrusionRole, float> role_times;
};

/**
 * @brief Collects the layers from the moves of a processed G-code. The height of a layer is the
 * height of its extrusions as in the G-code preview, custom G-code such as the start G-code does
 * not give a layer its height.
 */
std::vector<GCodeLayer> collect_gcode_layers(const MoveVertices& moves)
{
    constexpr std::size_t normal_time_index = static_cast<std::size_t>(TimeMode::Normal);

    std::vector<GCodeLayer> layers;
    for (const MoveVertex& move : moves) {
        if (move.layer_id >= layers.size()) {
            layers.resize(static_cast<std::size_t>(move.layer_id) + 1);
        }

        GCodeLayer& layer     = layers[move.layer_id];
        const float move_time = move.time[normal_time_index];
        layer.time += move_time;

        if (move.type == MoveType::ToolChange) {
            ++layer.tool_change_count;
        }

        if (move.type != MoveType::Extrude) {
            continue;
        }

        layer.role_times[move.extrusion_role] += move_time;
        if (move.extrusion_role != Domain::GCodeExtrusionRole::Custom) {
            layer.z = move.position.z();
            layer.extruders.insert(move.extruder_id);
        }
    }

    return layers;
}

nlohmann::json
layer_to_json(const std::size_t layer_index, const GCodeLayer& layer, const bool includes_roles)
{
    nlohmann::json listed_layer    = nlohmann::json::object();
    listed_layer["index"]          = layer_index;
    listed_layer["z"]              = layer.z;
    listed_layer["time_s"]         = layer.time;
    listed_layer["tool_changes"]   = layer.tool_change_count;
    listed_layer["material_slots"] = layer.extruders;
    if (includes_roles) {
        nlohmann::json role_times = nlohmann::json::object();
        for (const auto& [role, time] : layer.role_times) {
            role_times[std::string(magic_enum::enum_name(role))] = time;
        }

        listed_layer["role_times_s"] = std::move(role_times);
    }

    return listed_layer;
}

} // namespace

GCodePreviewToolGroup::GCodePreviewToolGroup(Biz::ProjectInteractor& project_interactor) :
    m_project_interactor(project_interactor)
{}

void GCodePreviewToolGroup::register_tools(Biz::Mcp::ToolRegistry& tool_registry)
{
    tool_registry.register_tool(
        Tool{
            .name  = "get_gcode_layers",
            .title = "Get G-code layers",
            .description =
                "Lists the layers of the G-code of a sliced bed. Each layer has its height "
                "above the bed, its print time, the number of tool changes and the material "
                "slots that print in it, the first slot is 0. With include_roles it also has "
                "the print time of each kind of extrusion, for example Perimeter or "
                "InternalInfill. The layers are returned in pages, layer_count tells how many "
                "layers the G-code has. The bed must be sliced first.",
            .parameters =
                {make_bed_id_parameter(),
                 ToolParameter{
                     .name          = "first_layer",
                     .description   = "The index of the first returned layer. The lowest layer "
                                      "is 0.",
                     .value_schema  = Biz::Mcp::integer_value(0),
                     .default_value = 0,
                 },
                 ToolParameter{
                     .name          = "max_layers",
                     .description   = "The largest number of returned layers.",
                     .value_schema  = Biz::Mcp::integer_value(1, maximum_layer_count),
                     .default_value = default_layer_count,
                 },
                 ToolParameter{
                     .name          = "include_roles",
                     .description   = "Add the print time of each kind of extrusion to every "
                                      "layer.",
                     .value_schema  = Biz::Mcp::boolean_value(),
                     .default_value = false,
                 }},
            .annotations = {.read_only_hint = true},
            .handler     = [this](const nlohmann::json& arguments)
            { return get_gcode_layers(arguments); },
        }
    );
}

CallToolResult GCodePreviewToolGroup::get_gcode_layers(const nlohmann::json& arguments) const
{
    const tl::expected<Domain::SlicingId, std::string> slicing_id =
        find_bed_slicing_id(m_project_interactor, arguments);
    if (!slicing_id.has_value()) {
        return CallToolResult::error(slicing_id.error());
    }

    if (is_sla_bed(m_project_interactor, *slicing_id)) {
        return CallToolResult::error(sla_bed_has_no_gcode_message);
    }

    if (!is_bed_sliced(m_project_interactor, *slicing_id)) {
        return CallToolResult::error("The bed is not sliced. Call slice first.");
    }

    const std::vector<GCodeLayer> layers = collect_gcode_layers(
        *m_project_interactor.fdm_result_cache().get_result(*slicing_id)->get().const_moves()
    );

    float total_time = 0.f;
    for (const GCodeLayer& layer : layers) {
        total_time += layer.time;
    }

    const std::size_t first_layer = arguments.at("first_layer").get<std::size_t>();
    const std::size_t end_layer =
        std::min(layers.size(), first_layer + arguments.at("max_layers").get<std::size_t>());
    const bool includes_roles    = arguments.at("include_roles").get<bool>();
    nlohmann::json listed_layers = nlohmann::json::array();
    for (std::size_t layer_index = first_layer; layer_index < end_layer; ++layer_index) {
        listed_layers.push_back(layer_to_json(layer_index, layers[layer_index], includes_roles));
    }

    nlohmann::json gcode_layers  = nlohmann::json::object();
    gcode_layers["bed_id"]       = slicing_id->bed_instance_id;
    gcode_layers["layer_count"]  = layers.size();
    gcode_layers["total_time_s"] = total_time;
    gcode_layers["layers"]       = std::move(listed_layers);
    return CallToolResult::success(gcode_layers);
}

} // namespace Slic3r::App::Mcp
