#pragma once

#include <string>

#include <nlohmann/json.hpp>
#include <tl/expected.hpp>

#include "Slic3r/Biz/Mcp/ToolParameter.hpp"
#include "Slic3r/Domain/SlicingId.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App::Mcp {

/**
 * @brief The refusal of the tools that work with G-code, for a bed of an SLA printer.
 */
constexpr const char* sla_bed_has_no_gcode_message =
    "The bed belongs to an SLA printer, which has no G-code.";

/**
 * @brief Declares the optional argument bed_id of the tools that work with one bed.
 */
Biz::Mcp::ToolParameter make_bed_id_parameter();

/**
 * @brief Finds the bed from the argument bed_id, or the selected bed when it is not given.
 *
 * @return The id of the bed for slicing, or a message when the selected project has no such bed.
 */
tl::expected<Domain::SlicingId, std::string>
find_bed_slicing_id(Biz::ProjectInteractor& project_interactor, const nlohmann::json& arguments);

/**
 * @brief Tells whether the bed belongs to a printer group with an SLA printer.
 */
bool is_sla_bed(Biz::ProjectInteractor& project_interactor, Domain::SlicingId slicing_id);

/**
 * @brief Tells whether the bed has a complete slicing result, with G-code for an FDM printer or
 * with the layer files and the statistics for an SLA printer.
 */
bool is_bed_sliced(Biz::ProjectInteractor& project_interactor, Domain::SlicingId slicing_id);

} // namespace Slic3r::App::Mcp
