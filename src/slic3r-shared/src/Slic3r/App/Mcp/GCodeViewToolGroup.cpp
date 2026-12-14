#include "Slic3r/App/Mcp/GCodeViewToolGroup.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>
#include <fmt/ranges.h>
#include <magic_enum/magic_enum.hpp>

#include "BedLookup.hpp"
#include "Slic3r/Biz/FDMResultCache.hpp"
#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/StatusCache.hpp"
#include "Slic3r/Domain/Constants.hpp"

namespace Slic3r::App::Mcp {

using Biz::libpgcode::LineView;
using Biz::libpgcode::MoveVertex;
using Biz::libpgcode::MoveVertices;
using Biz::libpgcode::OptionType;
using Biz::Mcp::CallToolResult;
using Biz::Mcp::Tool;
using Biz::Mcp::ToolParameter;
using Domain::GCodeExtrusionRole;
using libvgcode::ViewType;
using Preview::GCodeViewLayers;
using Preview::GCodeViewMoves;
using Preview::GCodeViewState;
using Preview::GCodeViewStatus;

namespace {

constexpr const char* preview_not_shown_message =
    "The window does not show the preview. Call switch_view with the view preview first.";
constexpr const char* changed_during_call_message =
    "The G-code view changed during the call. Call get_gcode_view and try again.";

/**
 * @brief Returns the values of an enumeration that a client can name, in their order.
 */
template <typename Enumeration>
std::vector<Enumeration>
collect_nameable_values(const std::initializer_list<Enumeration> excluded_values)
{
    std::vector<Enumeration> values;
    for (const Enumeration value : magic_enum::enum_values<Enumeration>()) {
        if (std::ranges::find(excluded_values, value) == excluded_values.end()) {
            values.push_back(value);
        }
    }

    return values;
}

std::vector<ViewType> collect_view_types()
{
    return collect_nameable_values({ViewType::COUNT});
}

std::vector<OptionType> collect_options()
{
    return collect_nameable_values({OptionType::COUNT});
}

std::vector<GCodeExtrusionRole> collect_roles()
{
    return collect_nameable_values({GCodeExtrusionRole::None, GCodeExtrusionRole::Count});
}

template <typename Enumeration>
std::vector<std::string> collect_names(const std::vector<Enumeration>& values)
{
    std::vector<std::string> names;
    for (const Enumeration value : values) {
        names.emplace_back(magic_enum::enum_name(value));
    }

    return names;
}

/**
 * @brief Finds a value of an enumeration by the name that a client gave.
 */
template <typename Enumeration>
std::optional<Enumeration>
find_named_value(const std::vector<Enumeration>& nameable_values, const std::string& name)
{
    const std::optional<Enumeration> value = magic_enum::enum_cast<Enumeration>(name);
    if (!value.has_value() || std::ranges::find(nameable_values, *value) == nameable_values.end()) {
        return std::nullopt;
    }

    return value;
}

template <typename Enumeration>
bool contains_value(const std::vector<Enumeration>& values, const Enumeration value)
{
    return std::ranges::find(values, value) != values.end();
}

/**
 * @brief Rounds a length to a tenth of a micrometer to hide the rounding errors of float.
 */
double round_length(const float length_mm)
{
    return std::round(static_cast<double>(length_mm) * 10000.) / 10000.;
}

/**
 * @brief Finds the lowest layer at or above a height, with the tolerance of the layer slider.
 */
std::optional<std::size_t>
find_lowest_layer_at_or_above(const std::vector<float>& layer_zs, const double z)
{
    for (std::size_t layer = 0; layer < layer_zs.size(); ++layer) {
        if (layer_zs[layer] >= z - Domain::EPSILON) {
            return layer;
        }
    }

    return std::nullopt;
}

/**
 * @brief Finds the highest layer at or below a height, with the tolerance of the layer slider.
 */
std::optional<std::size_t>
find_highest_layer_at_or_below(const std::vector<float>& layer_zs, const double z)
{
    for (std::size_t layer = layer_zs.size(); layer > 0; --layer) {
        if (layer_zs[layer - 1] <= z + Domain::EPSILON) {
            return layer - 1;
        }
    }

    return std::nullopt;
}

/**
 * @brief Describes a move of the slicing result together with its line of the G-code.
 */
nlohmann::json move_to_json(const MoveVertex& move, const LineView& gcode)
{
    nlohmann::json described_move = nlohmann::json::object();
    described_move["gcode_line"]  = move.gcode_id;
    if (move.gcode_id >= 1 && move.gcode_id <= gcode.size()) {
        std::string_view gcode_text = gcode[move.gcode_id - 1];
        // Every line of the G-code ends with its line break.
        while (!gcode_text.empty() && (gcode_text.back() == '\n' || gcode_text.back() == '\r')) {
            gcode_text.remove_suffix(1);
        }

        described_move["gcode"] = std::string(gcode_text);
    }

    described_move["type"] = std::string(magic_enum::enum_name(move.type));
    if (move.is_extrusion()) {
        described_move["role"] = std::string(magic_enum::enum_name(move.extrusion_role));
    }

    described_move["layer"]    = move.layer_id;
    described_move["position"] = nlohmann::json::array(
        {round_length(move.position.x()),
         round_length(move.position.y()),
         round_length(move.position.z())}
    );
    return described_move;
}

/**
 * @brief Returns the slicing result of the selected bed, whose moves the preview shows.
 */
std::optional<Biz::FDMResultRef>
find_selected_bed_result(Biz::ProjectInteractor& project_interactor)
{
    return project_interactor.fdm_result_cache().get_result(
        project_interactor.selected_bed_slicing_id()
    );
}

} // namespace

GCodeViewToolGroup::GCodeViewToolGroup(const GCodeViewToolDependencies& dependencies) :
    m_project_interactor(dependencies.project_interactor),
    m_shown_view_type(dependencies.shown_view_type),
    m_gcode_view_control(dependencies.gcode_view_control)
{}

void GCodeViewToolGroup::register_tools(Biz::Mcp::ToolRegistry& tool_registry)
{
    tool_registry.register_tool(
        Tool{
            .name  = "get_gcode_view",
            .title = "Get G-code view",
            .description =
                "Tells what the preview shows of the G-code of the selected bed. view_type is "
                "the property that colors the toolpaths. layers tells which layers are shown, "
                "the lowest layer is 0 as in get_gcode_layers. moves tells which part of the "
                "shown layers the horizontal slider of the preview shows. A step is a position "
                "of that slider and stands for one line of the G-code that moves the tool. The "
                "steps are counted within the shown layers, or within the top shown layer when "
                "covers is top_layer. current is the move under the tool marker with its line "
                "of the G-code and its position in the coordinates of the G-code. options and "
                "roles tell which options of the toolbar and which kinds of extrusion the "
                "G-code has and whether they are shown. shells tells whether the objects are "
                "shown as transparent shells. The preview must be shown, see switch_view, and "
                "the selected bed must be sliced.",
            .annotations = {.read_only_hint = true},
            .handler     = [this](const nlohmann::json&) { return get_gcode_view(); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "set_gcode_view_layers",
            .title = "Set G-code view layers",
            .description =
                "Shows only the layers from first_layer to last_layer of the G-code of the "
                "selected bed, as the user does with the vertical slider of the preview. The "
                "indices are those of get_gcode_layers. A height can be given instead of an "
                "index. z_min starts at the lowest layer at or above it, z_max ends at the "
                "highest layer at or below it. An end that is not given stays. The same layer "
                "at both ends shows that layer alone. Two different layers end the one layer "
                "mode of the slider. Every change of the layers shows all moves of the shown "
                "layers again. Returns the new state as get_gcode_view does.",
            .parameters =
                {ToolParameter{
                     .name         = "first_layer",
                     .description  = "The index of the lowest shown layer.",
                     .value_schema = Biz::Mcp::integer_value(0),
                 },
                 ToolParameter{
                     .name         = "last_layer",
                     .description  = "The index of the highest shown layer.",
                     .value_schema = Biz::Mcp::integer_value(0),
                 },
                 ToolParameter{
                     .name         = "z_min",
                     .description  = "The height above the bed in millimeters from which the "
                                     "layers are shown. It can not be given with first_layer.",
                     .value_schema = Biz::Mcp::number_value(),
                 },
                 ToolParameter{
                     .name         = "z_max",
                     .description  = "The height above the bed in millimeters up to which the "
                                     "layers are shown. It can not be given with last_layer.",
                     .value_schema = Biz::Mcp::number_value(),
                 }},
            .annotations = {.idempotent_hint = true},
            .handler     = [this](const nlohmann::json& arguments)
            { return set_gcode_view_layers(arguments); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "set_gcode_view_moves",
            .title = "Set G-code view moves",
            .description =
                "Shows only a part of the moves of the shown layers, as the user does with the "
                "horizontal slider of the preview. A step is a position of the slider and "
                "stands for one line of the G-code that moves the tool. The steps are counted "
                "from 0 within the shown layers, get_gcode_view tells their number. The tool "
                "marker stands at the last shown move. last_gcode_line shows the moves up to "
                "the last step at or before that line of the G-code. An end that is not given "
                "stays. Every change of the layers shows all steps again. Returns the new state "
                "as get_gcode_view does.",
            .parameters =
                {ToolParameter{
                     .name         = "first_step",
                     .description  = "The first shown step. It can not be given while the "
                                     "slider covers only the top layer.",
                     .value_schema = Biz::Mcp::integer_value(0),
                 },
                 ToolParameter{
                     .name         = "last_step",
                     .description  = "The last shown step.",
                     .value_schema = Biz::Mcp::integer_value(0),
                 },
                 ToolParameter{
                     .name = "last_gcode_line",
                     .description =
                         "A line of the G-code, the first line is 1. The moves are "
                         "shown up to the last step at or before it. It can not be "
                         "given with last_step.",
                     .value_schema =
                         Biz::Mcp::integer_value(1, std::numeric_limits<std::uint32_t>::max()),
                 }},
            .annotations = {.idempotent_hint = true},
            .handler     = [this](const nlohmann::json& arguments)
            { return set_gcode_view_moves(arguments); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "set_gcode_view_style",
            .title = "Set G-code view style",
            .description =
                "Changes how the preview shows the G-code of the selected bed, as the user does "
                "with the legend and the toolbar of the preview. view_type chooses the property "
                "that colors the toolpaths. options shows or hides the options of the toolbar, "
                "for example the travels or the seams. roles shows or hides the extrusions of a "
                "kind, for example InternalInfill. shells shows the objects as transparent "
                "shells. The changes last until the application ends and are not saved in its "
                "settings. Everything is checked before the first change, so a refused call "
                "changes nothing. Returns the new state as get_gcode_view does.",
            .parameters =
                {ToolParameter{
                     .name        = "view_type",
                     .description = "The property that colors the toolpaths. get_gcode_view "
                                    "lists the view types that the G-code has.",
                     .value_schema =
                         Biz::Mcp::enumeration_value(collect_names(collect_view_types())),
                 },
                 ToolParameter{
                     .name        = "options",
                     .description = fmt::format(
                         "The options to show with true and to hide with false by their "
                         "names, which are {}. get_gcode_view lists the options that the "
                         "G-code has.",
                         fmt::join(collect_names(collect_options()), ", ")
                     ),
                     .value_schema = Biz::Mcp::object_value(),
                 },
                 ToolParameter{
                     .name        = "roles",
                     .description = fmt::format(
                         "The kinds of extrusion to show with true and to hide with false "
                         "by their names, which are {}. get_gcode_view lists the kinds "
                         "that the G-code has.",
                         fmt::join(collect_names(collect_roles()), ", ")
                     ),
                     .value_schema = Biz::Mcp::object_value(),
                 },
                 ToolParameter{
                     .name         = "shells",
                     .description  = "Whether the objects are shown as transparent shells.",
                     .value_schema = Biz::Mcp::boolean_value(),
                 }},
            .annotations = {.idempotent_hint = true},
            .handler     = [this](const nlohmann::json& arguments)
            { return set_gcode_view_style(arguments); },
        }
    );
}

CallToolResult GCodeViewToolGroup::get_gcode_view() const
{
    const tl::expected<GCodeViewState, std::string> state = find_ready_gcode_view_state();
    if (!state.has_value()) {
        return CallToolResult::error(state.error());
    }

    return CallToolResult::success(gcode_view_to_json(*state));
}

CallToolResult GCodeViewToolGroup::set_gcode_view_layers(const nlohmann::json& arguments)
{
    const tl::expected<GCodeViewState, std::string> state = find_ready_gcode_view_state();
    if (!state.has_value()) {
        return CallToolResult::error(state.error());
    }

    const bool has_first_layer = arguments.contains("first_layer");
    const bool has_last_layer  = arguments.contains("last_layer");
    const bool has_z_min       = arguments.contains("z_min");
    const bool has_z_max       = arguments.contains("z_max");
    if (!has_first_layer && !has_last_layer && !has_z_min && !has_z_max) {
        return CallToolResult::error(
            "Give at least one of first_layer, last_layer, z_min and z_max."
        );
    }

    if (has_first_layer && has_z_min) {
        return CallToolResult::error(
            "The arguments first_layer and z_min both set the lowest shown layer. Give one of "
            "them."
        );
    }

    if (has_last_layer && has_z_max) {
        return CallToolResult::error(
            "The arguments last_layer and z_max both set the highest shown layer. Give one of "
            "them."
        );
    }

    const std::vector<float>& layer_zs = state->layers.layer_zs;
    for (const char* argument_name : {"first_layer", "last_layer"}) {
        if (arguments.contains(argument_name)
            && arguments.at(argument_name).get<std::size_t>() >= layer_zs.size())
        {
            return CallToolResult::error(
                fmt::format(
                    "The G-code has {} layers, so {} can be at most {}.",
                    layer_zs.size(),
                    argument_name,
                    layer_zs.size() - 1
                )
            );
        }
    }

    std::size_t first_layer = has_first_layer ?
        arguments.at("first_layer").get<std::size_t>() :
        state->layers.first_shown_layer;
    std::size_t last_layer  = has_last_layer ?
         arguments.at("last_layer").get<std::size_t>() :
         state->layers.last_shown_layer;
    if (has_z_min) {
        const double z_min = arguments.at("z_min").get<double>();
        const std::optional<std::size_t> found_layer =
            find_lowest_layer_at_or_above(layer_zs, z_min);
        if (!found_layer.has_value()) {
            return CallToolResult::error(
                fmt::format(
                    "No layer lies at or above z_min {}. The highest layer is at {} mm.",
                    z_min,
                    std::ranges::max(layer_zs)
                )
            );
        }

        first_layer = *found_layer;
    }

    if (has_z_max) {
        const double z_max = arguments.at("z_max").get<double>();
        const std::optional<std::size_t> found_layer =
            find_highest_layer_at_or_below(layer_zs, z_max);
        if (!found_layer.has_value()) {
            return CallToolResult::error(
                fmt::format(
                    "No layer lies at or below z_max {}. The lowest layer is at {} mm.",
                    z_max,
                    std::ranges::min(layer_zs)
                )
            );
        }

        last_layer = *found_layer;
    }

    if (first_layer > last_layer) {
        return CallToolResult::error(
            fmt::format(
                "The first layer {} at {} mm is above the last layer {} at {} mm.",
                first_layer,
                layer_zs[first_layer],
                last_layer,
                layer_zs[last_layer]
            )
        );
    }

    if (!m_gcode_view_control.show_gcode_layers(first_layer, last_layer)) {
        return CallToolResult::error(changed_during_call_message);
    }

    return get_gcode_view();
}

CallToolResult GCodeViewToolGroup::set_gcode_view_moves(const nlohmann::json& arguments)
{
    const tl::expected<GCodeViewState, std::string> state = find_ready_gcode_view_state();
    if (!state.has_value()) {
        return CallToolResult::error(state.error());
    }

    const bool has_first_step      = arguments.contains("first_step");
    const bool has_last_step       = arguments.contains("last_step");
    const bool has_last_gcode_line = arguments.contains("last_gcode_line");
    if (!has_first_step && !has_last_step && !has_last_gcode_line) {
        return CallToolResult::error(
            "Give at least one of first_step, last_step and last_gcode_line."
        );
    }

    if (has_last_step && has_last_gcode_line) {
        return CallToolResult::error(
            "The arguments last_step and last_gcode_line both set the last shown move. Give one "
            "of them."
        );
    }

    const GCodeViewMoves& moves = state->moves;
    if (has_first_step && moves.covers_only_top_layer) {
        return CallToolResult::error(
            "The horizontal slider covers only the top layer and has one thumb, so first_step "
            "can not be given. Show one layer with set_gcode_view_layers and use last_step."
        );
    }

    for (const char* argument_name : {"first_step", "last_step"}) {
        if (arguments.contains(argument_name)
            && arguments.at(argument_name).get<std::size_t>() >= moves.step_count)
        {
            return CallToolResult::error(
                fmt::format(
                    "The shown layers have {} steps, so {} can be at most {}.",
                    moves.step_count,
                    argument_name,
                    moves.step_count - 1
                )
            );
        }
    }

    // The hidden lower thumb of a slider that covers only the top layer stays at its start.
    const std::size_t kept_first_step = moves.covers_only_top_layer ? 0 : moves.first_shown_step;
    const std::size_t first_step =
        has_first_step ? arguments.at("first_step").get<std::size_t>() : kept_first_step;
    std::size_t last_step =
        has_last_step ? arguments.at("last_step").get<std::size_t>() : moves.last_shown_step;
    if (has_last_gcode_line) {
        const std::uint32_t gcode_line = arguments.at("last_gcode_line").get<std::uint32_t>();
        const std::optional<std::size_t> found_step =
            m_gcode_view_control.find_gcode_move_step(gcode_line);
        if (!found_step.has_value()) {
            return CallToolResult::error(
                fmt::format(
                    "The G-code line {} is before the first move of the shown layers. "
                    "get_gcode_view tells its line as first_gcode_line.",
                    gcode_line
                )
            );
        }

        last_step = *found_step;
    }

    if (first_step > last_step) {
        return CallToolResult::error(
            fmt::format("The first step {} is after the last step {}.", first_step, last_step)
        );
    }

    if (!m_gcode_view_control.show_gcode_move_steps(first_step, last_step)) {
        return CallToolResult::error(changed_during_call_message);
    }

    return get_gcode_view();
}

CallToolResult GCodeViewToolGroup::set_gcode_view_style(const nlohmann::json& arguments)
{
    const tl::expected<GCodeViewState, std::string> state = find_ready_gcode_view_state();
    if (!state.has_value()) {
        return CallToolResult::error(state.error());
    }

    const bool has_view_type = arguments.contains("view_type");
    const bool has_options   = arguments.contains("options");
    const bool has_roles     = arguments.contains("roles");
    const bool has_shells    = arguments.contains("shells");
    if (!has_view_type && !has_options && !has_roles && !has_shells) {
        return CallToolResult::error("Give at least one of view_type, options, roles and shells.");
    }

    // Everything is checked before the first change, so that a refused call changes nothing.
    std::optional<ViewType> view_type;
    if (has_view_type) {
        const std::string& view_type_name = arguments.at("view_type").get_ref<const std::string&>();
        view_type                         = find_named_value(collect_view_types(), view_type_name);
        if (!view_type.has_value() || !contains_value(state->available_view_types, *view_type)) {
            return CallToolResult::error(
                fmt::format(
                    "The G-code has no layer times, so the view type {} is not available.",
                    view_type_name
                )
            );
        }
    }

    std::vector<std::pair<OptionType, bool>> option_changes;
    if (has_options) {
        const std::vector<OptionType> options = collect_options();
        for (const auto& [option_name, is_shown] : arguments.at("options").items()) {
            const std::optional<OptionType> option = find_named_value(options, option_name);
            if (!option.has_value()) {
                return CallToolResult::error(
                    fmt::format(
                        "There is no option {}. The options are {}.",
                        option_name,
                        fmt::join(collect_names(options), ", ")
                    )
                );
            }

            if (!is_shown.is_boolean()) {
                return CallToolResult::error(
                    fmt::format("The value of the option {} must be true or false.", option_name)
                );
            }

            if (!contains_value(state->available_options, *option)) {
                return CallToolResult::error(
                    fmt::format(
                        "The G-code has no {}. get_gcode_view lists the options that it has.",
                        option_name
                    )
                );
            }

            option_changes.emplace_back(*option, is_shown.get<bool>());
        }
    }

    std::vector<std::pair<GCodeExtrusionRole, bool>> role_changes;
    if (has_roles) {
        const std::vector<GCodeExtrusionRole> roles = collect_roles();
        for (const auto& [role_name, is_shown] : arguments.at("roles").items()) {
            const std::optional<GCodeExtrusionRole> role = find_named_value(roles, role_name);
            if (!role.has_value()) {
                return CallToolResult::error(
                    fmt::format(
                        "There is no role {}. The roles are {}.",
                        role_name,
                        fmt::join(collect_names(roles), ", ")
                    )
                );
            }

            if (!is_shown.is_boolean()) {
                return CallToolResult::error(
                    fmt::format("The value of the role {} must be true or false.", role_name)
                );
            }

            if (!contains_value(state->available_roles, *role)) {
                return CallToolResult::error(
                    fmt::format(
                        "The G-code has no extrusions of the role {}. Its roles are {}.",
                        role_name,
                        fmt::join(collect_names(state->available_roles), ", ")
                    )
                );
            }

            role_changes.emplace_back(*role, is_shown.get<bool>());
        }
    }

    if (view_type.has_value() && !m_gcode_view_control.set_gcode_view_type(*view_type)) {
        return CallToolResult::error(changed_during_call_message);
    }

    for (const auto& [option, is_shown] : option_changes) {
        if (!m_gcode_view_control.set_gcode_option_shown(option, is_shown)) {
            return CallToolResult::error(changed_during_call_message);
        }
    }

    for (const auto& [role, is_shown] : role_changes) {
        if (!m_gcode_view_control.set_gcode_role_shown(role, is_shown)) {
            return CallToolResult::error(changed_during_call_message);
        }
    }

    if (has_shells && !m_gcode_view_control.set_shells_shown(arguments.at("shells").get<bool>())) {
        return CallToolResult::error(changed_during_call_message);
    }

    return get_gcode_view();
}

tl::expected<GCodeViewState, std::string> GCodeViewToolGroup::find_ready_gcode_view_state() const
{
    if (is_sla_bed(m_project_interactor, m_project_interactor.selected_bed_slicing_id())) {
        return tl::unexpected(std::string(sla_bed_has_no_gcode_message));
    }

    if (m_shown_view_type() != Render::ModuleType::Preview) {
        return tl::unexpected(std::string(preview_not_shown_message));
    }

    GCodeViewState state = m_gcode_view_control.gcode_view_state();
    if (state.status == GCodeViewStatus::NotFdm) {
        return tl::unexpected(
            std::string(
                "The selected bed belongs to an SLA printer. The G-code view exists only for "
                "FFF printers."
            )
        );
    }

    if (state.status == GCodeViewStatus::Empty) {
        return tl::unexpected(
            std::string("The preview shows no G-code of the selected bed. Call slice first.")
        );
    }

    if (state.status == GCodeViewStatus::NotInitialized) {
        return tl::unexpected(std::string(preview_not_shown_message));
    }

    // The viewer keeps the toolpaths of a slicing that a later change made invalid.
    const Domain::SlicingId slicing_id = m_project_interactor.selected_bed_slicing_id();
    if (state.status == GCodeViewStatus::Outdated
        || !is_bed_sliced(m_project_interactor, slicing_id))
    {
        const std::optional<Biz::Slicing::Status> slicing_status =
            m_project_interactor.status_cache().get_status(slicing_id);
        if (slicing_status.has_value()
            && (slicing_status->code == Biz::Slicing::StatusCode::Running
                || slicing_status->code == Biz::Slicing::StatusCode::Updating))
        {
            return tl::unexpected(
                std::string(
                    "The selected bed is being sliced. Call slice, it waits until the slicing "
                    "ends."
                )
            );
        }

        return tl::unexpected(
            std::string(
                "The G-code of the selected bed is older than the project. Call slice again."
            )
        );
    }

    return state;
}

nlohmann::json GCodeViewToolGroup::gcode_view_to_json(const GCodeViewState& state) const
{
    const GCodeViewLayers& layers  = state.layers;
    nlohmann::json shown_layers    = nlohmann::json::object();
    shown_layers["count"]          = layers.layer_zs.size();
    shown_layers["first"]          = layers.first_shown_layer;
    shown_layers["last"]           = layers.last_shown_layer;
    shown_layers["first_z"]        = round_length(layers.layer_zs[layers.first_shown_layer]);
    shown_layers["last_z"]         = round_length(layers.layer_zs[layers.last_shown_layer]);
    shown_layers["lowest_z"]       = round_length(std::ranges::min(layers.layer_zs));
    shown_layers["highest_z"]      = round_length(std::ranges::max(layers.layer_zs));
    shown_layers["one_layer_mode"] = layers.is_one_layer_mode;

    const GCodeViewMoves& moves = state.moves;
    nlohmann::json shown_moves  = nlohmann::json::object();
    shown_moves["step_count"]   = moves.step_count;
    shown_moves["first_step"]   = moves.first_shown_step;
    shown_moves["last_step"]    = moves.last_shown_step;
    shown_moves["covers"]       = moves.covers_only_top_layer ? "top_layer" : "shown_layers";
    const std::optional<Biz::FDMResultRef> result = find_selected_bed_result(m_project_interactor);
    if (result.has_value()) {
        const MoveVertices& result_moves = *result->get().const_moves();
        if (moves.first_reachable_move < result_moves.size()
            && moves.last_reachable_move < result_moves.size()
            && moves.last_shown_move < result_moves.size())
        {
            shown_moves["first_gcode_line"] = result_moves[moves.first_reachable_move].gcode_id;
            shown_moves["last_gcode_line"]  = result_moves[moves.last_reachable_move].gcode_id;
            shown_moves["current"] =
                move_to_json(result_moves[moves.last_shown_move], *result->get().const_gcode());
        }
    }

    nlohmann::json options = nlohmann::json::object();
    for (const OptionType option : state.available_options) {
        options[std::string(magic_enum::enum_name(option))] =
            contains_value(state.shown_options, option);
    }

    nlohmann::json roles = nlohmann::json::object();
    for (const GCodeExtrusionRole role : state.available_roles) {
        roles[std::string(magic_enum::enum_name(role))] = contains_value(state.shown_roles, role);
    }

    nlohmann::json gcode_view = nlohmann::json::object();
    gcode_view["bed_id"]      = m_project_interactor.selected_bed_slicing_id().bed_instance_id;
    gcode_view["view_type"]   = std::string(magic_enum::enum_name(state.view_type));
    gcode_view["available_view_types"] = collect_names(state.available_view_types);
    gcode_view["layers"]               = std::move(shown_layers);
    gcode_view["moves"]                = std::move(shown_moves);
    gcode_view["options"]              = std::move(options);
    gcode_view["roles"]                = std::move(roles);
    gcode_view["shells"]               = state.are_shells_shown;
    return gcode_view;
}

} // namespace Slic3r::App::Mcp
