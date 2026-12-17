#include "BedLookup.hpp"

#include <fmt/format.h>

#include "Slic3r/Biz/FDMResultCache.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/SLAResultCache.hpp"
#include "Slic3r/Biz/Slicing/SlicingInteractor.hpp"
#include "Slic3r/Biz/StatusCache.hpp"
#include "Slic3r/Domain/BedInstance.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/PrintStatistics.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "libslic3r/SLAResult.hpp"

namespace Slic3r::App::Mcp {

namespace {

constexpr const char* bed_id_parameter_name = "bed_id";

bool has_bed(const Domain::Project& project, const std::size_t bed_id)
{
    for (const std::unique_ptr<Domain::ConfigContainer>& config_container :
         project.config_containers())
    {
        for (const std::unique_ptr<Domain::BedInstance>& bed_instance :
             config_container->bed_instances())
        {
            if (bed_instance->id().id == bed_id) {
                return true;
            }
        }
    }

    return false;
}

} // namespace

Biz::Mcp::ToolParameter make_bed_id_parameter()
{
    return Biz::Mcp::ToolParameter{
        .name = bed_id_parameter_name,
        .description =
            "Id of the bed from get_state. The selected bed is used when it is not given.",
        .value_schema = Biz::Mcp::integer_value(1),
    };
}

tl::expected<Domain::SlicingId, std::string>
find_bed_slicing_id(Biz::ProjectInteractor& project_interactor, const nlohmann::json& arguments)
{
    const Domain::SlicingId selected_bed_slicing_id = project_interactor.selected_bed_slicing_id();
    const Domain::SlicingId slicing_id{
        selected_bed_slicing_id.project_id,
        arguments.contains(bed_id_parameter_name) ?
            arguments.at(bed_id_parameter_name).get<std::size_t>() :
            selected_bed_slicing_id.bed_instance_id
    };

    // The interactors assert that the bed and its slicing process exist.
    if (!has_bed(project_interactor.selected_project(), slicing_id.bed_instance_id)
        || project_interactor.slicing_interactor().find_process_state(slicing_id) == nullptr
        || !project_interactor.status_cache().get_status(slicing_id).has_value())
    {
        return tl::unexpected(
            fmt::format(
                "There is no bed with the id {} in the selected project. "
                "Call get_state to list the beds.",
                slicing_id.bed_instance_id
            )
        );
    }

    return slicing_id;
}

bool is_sla_bed(Biz::ProjectInteractor& project_interactor, const Domain::SlicingId slicing_id)
{
    const Domain::ConfigContainer* config_container =
        project_interactor.project(slicing_id.project_id)
            .find_config_container_by_bed_instance_id(slicing_id.bed_instance_id);
    return config_container != nullptr
        && config_container->print_technology() == Domain::PrinterTechnology::SLA;
}

bool is_bed_sliced(Biz::ProjectInteractor& project_interactor, const Domain::SlicingId slicing_id)
{
    const std::optional<Biz::Slicing::Status> status =
        project_interactor.status_cache().get_status(slicing_id);
    if (!status.has_value() || status->code != Biz::Slicing::StatusCode::Finished) {
        return false;
    }

    if (is_sla_bed(project_interactor, slicing_id)) {
        const Biz::SLAResultOptRef sla_result =
            project_interactor.sla_result_cache().get_result(slicing_id);
        // The layer files come after the layers and the statistics, in their own notification.
        return sla_result.has_value()
            && sla_result->get().export_data != nullptr
            && sla_result->get().export_data->print_statistics.has_value()
            && !sla_result->get().export_data->files.data.empty();
    }

    const std::optional<Biz::FDMResultRef> result =
        project_interactor.fdm_result_cache().get_result(slicing_id);
    // The cache holds also a preview result that has no G-code yet.
    return result.has_value()
        && std::holds_alternative<Domain::FullPrintStatistics>(result->get().print_statistics);
}

} // namespace Slic3r::App::Mcp
