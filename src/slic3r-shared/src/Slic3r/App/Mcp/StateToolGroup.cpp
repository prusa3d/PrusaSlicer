#include "Slic3r/App/Mcp/StateToolGroup.hpp"

#include <algorithm>
#include <vector>

#include <magic_enum/magic_enum.hpp>

#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/IUndoProvider.hpp"
#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Biz/StatusCache.hpp"
#include "Slic3r/Domain/BedInstance.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/ModelInstance.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "Slic3r/Domain/Workbench.hpp"
#include "Slic3r/Version.hpp"
#include "ToolJsonUtils.hpp"

namespace Slic3r::App::Mcp {

using Biz::Mcp::CallToolResult;
using Biz::Mcp::Tool;
using Biz::Mcp::ToolParameter;

namespace {

constexpr int default_object_limit = 50;
constexpr int max_object_limit     = 200;

nlohmann::json projects_to_json(Biz::ProjectInteractor& project_interactor)
{
    const Domain::Workbench::ProjectMap& open_projects = project_interactor.workbench().projects();

    // The map is not ordered and the client should get the projects always in the same order.
    std::vector<Domain::SelectionId> project_ids;
    project_ids.reserve(open_projects.size());
    for (const auto& [project_id, project] : open_projects) {
        project_ids.push_back(project_id);
    }

    std::ranges::sort(project_ids);

    nlohmann::json projects = nlohmann::json::array();
    for (const Domain::SelectionId project_id : project_ids) {
        const Domain::Project& project = open_projects.at(project_id);

        nlohmann::json project_state = nlohmann::json::object();
        project_state["id"]          = project_id;
        project_state["name"]        = project.file_name();
        project_state["file_path"]   = project.loaded_file_path().string();
        project_state["has_unsaved_changes"] =
            project_interactor.backup_store().is_project_unsaved(project_id);
        projects.push_back(std::move(project_state));
    }

    return projects;
}

nlohmann::json printer_groups_to_json(Biz::ProjectInteractor& project_interactor)
{
    const Domain::SelectionId project_id = project_interactor.selected_project_id();
    const Biz::Scene::BedSelection& bed_selection =
        project_interactor.scene_interactor().bed_selection();

    nlohmann::json printer_groups = nlohmann::json::array();
    for (const std::unique_ptr<Domain::ConfigContainer>& config_container :
         project_interactor.selected_project().config_containers())
    {
        const std::size_t config_container_id         = config_container->id().id;
        const Domain::Preset::SelectedPreset& presets = config_container->selected_preset();

        nlohmann::json material_presets = nlohmann::json::array();
        for (const Domain::Preset::EvaluatedMaterialPreset::Preset& material : presets.materials) {
            material_presets.push_back(material.name);
        }

        nlohmann::json beds = nlohmann::json::array();
        for (const std::unique_ptr<Domain::BedInstance>& bed_instance :
             config_container->bed_instances())
        {
            const std::size_t bed_id = bed_instance->id().id;
            const std::optional<Biz::Slicing::Status> slicing_status =
                project_interactor.status_cache().get_status(Domain::SlicingId{project_id, bed_id});

            nlohmann::json bed = nlohmann::json::object();
            bed["id"]          = bed_id;
            bed["is_selected"] =
                bed_selection.is_selected(Domain::BedRef{config_container_id, bed_id});
            bed["instance_count"] = bed_instance->model_instances.size();
            bed["slicing_status"] = slicing_status.has_value() ?
                nlohmann::json(magic_enum::enum_name(slicing_status->code)) :
                nlohmann::json(nullptr);
            beds.push_back(std::move(bed));
        }

        nlohmann::json printer_group = nlohmann::json::object();
        printer_group["id"]          = config_container_id;
        printer_group["is_selected"] =
            config_container_id == project_interactor.selected_config_container_id();
        printer_group["technology"]       = magic_enum::enum_name(presets.technology());
        printer_group["printer_model"]    = presets.hw_config.name;
        printer_group["printer_preset"]   = presets.printer.name;
        printer_group["print_preset"]     = presets.print.name;
        printer_group["material_presets"] = std::move(material_presets);
        printer_group["beds"]             = std::move(beds);
        printer_groups.push_back(std::move(printer_group));
    }

    return printer_groups;
}

nlohmann::json selection_to_json(const Biz::Scene::ObjectSelection& selection)
{
    nlohmann::json selected_elements = nlohmann::json::array();
    for (const Domain::ElementRef& element : selection.elements) {
        if (element.is_wipe_tower()) {
            continue;
        }

        nlohmann::json selected_element = nlohmann::json::object();
        selected_element["object_id"]   = element.object_id;
        if (element.has_instance()) {
            selected_element["instance_id"] = element.instance_id;
        }

        if (element.has_volume()) {
            selected_element["volume_id"] = element.volume_id;
        }

        selected_elements.push_back(std::move(selected_element));
    }

    return selected_elements;
}

/**
 * @brief Tells whether an SLA printer prints the object, so that it has the settings of an SLA
 * object and no settings of its volumes. The printer group of its first instance decides.
 */
bool is_printed_by_sla_printer(const Domain::Project& project, const Domain::ModelObject& object)
{
    if (object.instances.empty()) {
        return false;
    }

    const Domain::ConfigContainer* config_container =
        project.find_config_container(object.instances.front()->get_last_bed().config_container_id);
    return config_container != nullptr
        && config_container->print_technology() == Domain::PrinterTechnology::SLA;
}

nlohmann::json object_to_json(const Domain::Project& project, const Domain::ModelObject& object)
{
    const bool is_sla_object                 = is_printed_by_sla_printer(project, object);
    const Domain::ConfigBox* object_settings = &object.object_settings;
    if (is_sla_object) {
        object_settings = &object.object_settings_sla;
    }

    nlohmann::json volumes = nlohmann::json::array();
    for (const Domain::ModelVolume* volume : object.volumes) {
        nlohmann::json volume_state = nlohmann::json::object();
        volume_state["id"]          = volume->id().id;
        volume_state["name"]        = volume->name;
        volume_state["type"]        = volume_type_name(volume->type());
        volume_state["facet_count"] = volume->mesh().facets_count();
        volume_state["position"]    = vector_to_json(volume->get_offset());
        if (!is_sla_object) {
            volume_state["settings"] = config_box_to_json(volume->volume_settings);
        }

        nlohmann::json painting = painted_states_to_json(*volume);
        if (!painting.empty()) {
            volume_state["painting"] = std::move(painting);
        }

        volumes.push_back(std::move(volume_state));
    }

    nlohmann::json instances = nlohmann::json::array();
    for (const Domain::ModelInstance* instance : object.instances) {
        nlohmann::json instance_state  = nlohmann::json::object();
        instance_state["id"]           = instance->id().id;
        instance_state["is_printable"] = instance->printable;
        instance_state["bed_id"]       = instance->get_last_bed().instance_id;
        instance_state["bounding_box"] = bounding_box_to_json(
            Biz::Algorithms::ModelObject::instance_bounding_box(object, *instance)
        );
        instances.push_back(std::move(instance_state));
    }

    nlohmann::json object_state = nlohmann::json::object();
    object_state["id"]          = object.id().id;
    object_state["name"]        = object.name;
    object_state["height"]      = object.max_z();
    object_state["settings"]    = config_box_to_json(*object_settings);
    if (!object.layer_config_ranges.empty()) {
        object_state["height_ranges"] = height_ranges_to_json(object);
    }

    object_state["volumes"]   = std::move(volumes);
    object_state["instances"] = std::move(instances);
    return object_state;
}

} // namespace

StateToolGroup::
    StateToolGroup(Biz::ProjectInteractor& project_interactor, const Navigator& navigator) :
    m_project_interactor(project_interactor),
    m_navigator(navigator)
{}

void StateToolGroup::register_tools(Biz::Mcp::ToolRegistry& tool_registry)
{
    tool_registry.register_tool(
        Tool{
            .name  = "get_state",
            .title = "Get application state",
            .description =
                "Returns the open projects and for the selected project its printer groups with "
                "the printer technology, FFF or SLA, the selected presets, their beds with the "
                "slicing status, the selected objects and whether undo and redo are possible. "
                "Call it first to learn the ids. "
                "While open_modal_dialog is not null, the tools that change something are refused. "
                "LoadingProgress closes by itself when the loading of a file ends, any other "
                "dialog stays until the user closes it.",
            .annotations = {.read_only_hint = true, .idempotent_hint = true},
            .handler     = [this](const nlohmann::json&) { return get_state(); },
        }
    );

    tool_registry.register_tool(
        Tool{
            .name  = "get_objects",
            .title = "Get objects",
            .description =
                "Returns the objects of the selected project with their ids, volumes and "
                "instances. A volume is a part, a modifier or another piece of an object. "
                "An instance is one copy of the object on a bed, with its bounding box in "
                "millimeters. An object has its height, which is the upper limit of a height "
                "range, its own settings and its height_ranges. A volume has its own settings "
                "and in painting the states that it is painted with. An object on a bed of an "
                "SLA printer has the settings of an SLA object and its volumes have none.",
            .parameters =
                {ToolParameter{
                     .name          = "limit",
                     .description   = "Maximum number of returned objects.",
                     .value_schema  = Biz::Mcp::integer_value(1, max_object_limit),
                     .default_value = default_object_limit,
                 },
                 ToolParameter{
                     .name          = "offset",
                     .description   = "Number of objects to skip.",
                     .value_schema  = Biz::Mcp::integer_value(0),
                     .default_value = 0,
                 }},
            .annotations = {.read_only_hint = true, .idempotent_hint = true},
            .handler = [this](const nlohmann::json& arguments) { return get_objects(arguments); },
        }
    );
}

CallToolResult StateToolGroup::get_state() const
{
    nlohmann::json application = nlohmann::json::object();
    application["name"]        = Slic3r::APP_NAME;
    application["version"]     = Slic3r::VERSION;

    const Biz::Scene::ObjectSelection& selection =
        m_project_interactor.scene_interactor().object_selection();
    const Biz::IUndoProvider& undo_provider = m_project_interactor.undo_provider();

    nlohmann::json state         = nlohmann::json::object();
    state["application"]         = std::move(application);
    state["projects"]            = projects_to_json(m_project_interactor);
    state["selected_project_id"] = m_project_interactor.selected_project_id();
    state["printer_groups"]      = printer_groups_to_json(m_project_interactor);
    state["selected_elements"]   = selection_to_json(selection);
    state["can_undo"]            = undo_provider.is_undo_possible();
    state["can_redo"]            = undo_provider.is_redo_possible();
    state["open_modal_dialog"]   = m_navigator.is_any_modal_dialog_opened() ?
          nlohmann::json(magic_enum::enum_name(m_navigator.current_modal_dialog())) :
          nlohmann::json(nullptr);
    return CallToolResult::success(state);
}

CallToolResult StateToolGroup::get_objects(const nlohmann::json& arguments) const
{
    const Domain::Project& project             = m_project_interactor.selected_project();
    const Domain::ModelObjectPtrs& all_objects = project.model().objects;
    const std::size_t offset =
        std::min(arguments.at("offset").get<std::size_t>(), all_objects.size());
    const std::size_t count =
        std::min(arguments.at("limit").get<std::size_t>(), all_objects.size() - offset);

    nlohmann::json objects = nlohmann::json::array();
    for (std::size_t object_index = offset; object_index < offset + count; ++object_index) {
        objects.push_back(object_to_json(project, *all_objects[object_index]));
    }

    nlohmann::json result        = nlohmann::json::object();
    result["objects"]            = std::move(objects);
    result["total_object_count"] = all_objects.size();
    return CallToolResult::success(result);
}

} // namespace Slic3r::App::Mcp
