#include "Slic3r/Biz/ExtruderInteractor.hpp"

#include "Slic3r/Biz/Algorithms/TriangleSelector.hpp"
#include "Slic3r/Biz/Algorithms/VirtualExtruder.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/ModelInstance.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "Slic3r/Domain/TriangleSelector.hpp"
#include "Slic3r/Domain/Workbench.hpp"
#include "Slic3r/Log.hpp"

#include <algorithm>
#include <functional>
#include <fmt/ranges.h>
#include <limits>
#include <map>
#include <ranges>
#include <set>
#include <string>
#include <utility>
#include <vector>

using Slic3r::Domain::ConfigBox;
using Slic3r::Domain::ConfigContainer;
using Slic3r::Domain::ConfigItem;
using Slic3r::Domain::ConfigItemDef;
using Slic3r::Domain::ModelInstance;
using Slic3r::Domain::ModelObject;
using Slic3r::Domain::PrinterTechnology;
using Slic3r::Domain::Project;
using Slic3r::Domain::SelectionId;
using Slic3r::Domain::VirtualExtruder;
using Slic3r::Domain::VirtualExtruderComponent;
using Slic3r::Domain::VirtualExtruderGradientStop;
using Slic3r::Domain::VirtualExtruders;
using Slic3r::Domain::Workbench;
using Slic3r::Domain::TriangleSelector::TRIANGLE_STATE_TYPE_COUNT;

namespace Slic3r::Biz {

namespace {
/**
 * @brief Physical extruder slot count of the given config container.
 * @return 0 when the config container is not FDM.
 */
unsigned int physical_slot_count(const ConfigContainer& config_container)
{
    if (config_container.print_technology() != PrinterTechnology::FFF) {
        return 0;
    }

    return static_cast<unsigned int>(
        config_container.selected_preset().hw_config.material_slot_count()
    );
}

bool is_extruder_item(const ConfigItem& item)
{
    return item.name() == "extruder"
        || item.def().option_group
        == ConfigItemDef::OptionGroup::Print_MultiMaterial_ExtruderAssignment;
}

std::vector<std::reference_wrapper<const ConfigItem>> extruder_items(const ConfigBox& box)
{
    std::vector<std::reference_wrapper<const ConfigItem>> result = box.overrides.overridden_items();
    result.insert(result.end(), box.items.all_items().begin(), box.items.all_items().end());
    std::erase_if(result, [](const ConfigItem& item) { return !is_extruder_item(item); });
    return result;
}

std::set<unsigned int> extruders_of(const ConfigBox& box)
{
    std::set<unsigned int> ids;
    for (const ConfigItem& item : extruder_items(box)) {
        ids.insert(static_cast<unsigned int>(item.get<int>()));
    }
    return ids;
}

std::set<unsigned int> painted_extruders(const Domain::ModelVolume& volume)
{
    std::set<unsigned int> ids;
    const std::vector<bool>& used_states = volume.mm_segmentation_facets.get_data().used_states;
    for (unsigned int id = 1; id < used_states.size(); ++id) {
        if (used_states[id]) {
            ids.insert(id);
        }
    }
    return ids;
}

bool changes_extruder(const Domain::CustomGCode::Item& item)
{
    using Domain::CustomGCode::Type;
    return item.type == Type::ToolChange || item.type == Type::ColorChange;
}

ExtruderTargets
make_replacements(const std::vector<ExtruderUsage>& usages, const ExtruderTargets& targets)
{
    ExtruderTargets result;
    for (const ExtruderUsage& usage : usages) {
        const auto target = targets.find(usage.extruder_id);
        if (target == targets.end()) {
            continue;
        }
        result[usage.extruder_id] = target->second;
    }
    return result;
}

void retarget(VirtualExtruder& mix, const ExtruderTargets& targets)
{
    const auto target_of = [&](unsigned int id)
    {
        const auto target = targets.find(id);
        return target != targets.end() ? target->second : id;
    };
    const VirtualExtruder original = mix;

    if (mix.gradient.has_value()) {
        for (VirtualExtruderGradientStop& stop : mix.gradient->stops) {
            stop.extruder_id = target_of(stop.extruder_id);
        }
    }

    Domain::VirtualExtruderComponents components;
    for (const VirtualExtruderComponent& component : mix.components) {
        const unsigned int id = target_of(component.extruder_id);
        const auto same = std::ranges::find(components, id, &VirtualExtruderComponent::extruder_id);
        if (same == components.end()) {
            components.push_back({id, component.ratio});
        } else {
            same->ratio += component.ratio;
        }
    }
    mix.components = std::move(components);

    if (mix != original) {
        mix.color.reset();
    }
}

void remap_extruders(ConfigBox& box, const ExtruderTargets& replacements)
{
    const auto remap = [&](ConfigItem& item)
    {
        if (!is_extruder_item(item)) {
            return;
        }
        const auto it = replacements.find(static_cast<unsigned int>(item.get<int>()));
        if (it != replacements.end()) {
            item.set(static_cast<int>(it->second));
        }
    };

    std::ranges::for_each(box.items.all_items(), remap);
    for (const ConfigItem& item : box.overrides.overridden_items()) {
        remap(*box.overrides.find(item.name()));
    }
}

void remap_extruders(Domain::CustomGCode::Info& custom_gcode, const ExtruderTargets& replacements)
{
    for (Domain::CustomGCode::Item& item : custom_gcode.gcodes) {
        const auto it = replacements.find(static_cast<unsigned int>(item.extruder));
        if (changes_extruder(item) && it != replacements.end()) {
            item.extruder = static_cast<int>(it->second);
        }
    }
}

} // namespace

ExtruderInteractor::ExtruderInteractor(
    Workbench& workbench,
    Preset::PresetInteractor& preset_interactor,
    Scene::SceneInteractor& scene_interactor
) :
    m_workbench(workbench),
    m_preset_interactor(preset_interactor),
    m_scene_interactor(scene_interactor)
{}

const VirtualExtruders&
ExtruderInteractor::virtual_extruders(SelectionId project_id, SelectionId config_container_id) const
{
    // Empty fallback for an unknown project or printer group.
    static const VirtualExtruders empty_virtual_extruders;

    const Project* project = m_workbench.find_project_by_id(project_id);
    if (project == nullptr) {
        return empty_virtual_extruders;
    }

    const ConfigContainer* config_container = project->find_config_container(config_container_id);
    if (config_container == nullptr) {
        return empty_virtual_extruders;
    }

    return config_container->virtual_extruders();
}

bool ExtruderInteractor::is_extruder_enabled(
    SelectionId project_id,
    SelectionId config_container_id,
    unsigned int extruder_id
) const
{
    const Project* project = m_workbench.find_project_by_id(project_id);
    const ConfigContainer* config_container =
        project ? project->find_config_container(config_container_id) : nullptr;
    if (config_container == nullptr) {
        return false;
    }

    const std::vector<unsigned int> physical_ids = Algorithms::VirtualExtruder::
        expand_virtual_extruders_1based({extruder_id}, config_container->virtual_extruders());
    return std::ranges::all_of(
        physical_ids,
        [&](unsigned int id)
        { return id > 0 && config_container->selected_preset().is_extruder_enabled(id - 1); }
    );
}

tl::expected<void, std::string> ExtruderInteractor::set_virtual_extruders(
    SelectionId project_id,
    SelectionId config_container_id,
    const VirtualExtruders& virtual_extruders
)
{
    Project* project = m_workbench.find_project_by_id(project_id);
    if (project == nullptr) {
        return tl::make_unexpected(std::string("Project not found."));
    }

    ConfigContainer* config_container = project->find_config_container(config_container_id);
    if (config_container == nullptr) {
        return tl::make_unexpected(std::string("Printer group not found."));
    }

    VirtualExtruders normalized_virtual_extruders =
        Algorithms::VirtualExtruder::normalize_virtual_extruders(virtual_extruders);

    const unsigned int physical_slots = physical_slot_count(*config_container);
    constexpr unsigned int max_virtual_extruder_id =
        static_cast<unsigned int>(TRIANGLE_STATE_TYPE_COUNT) - 1;

    std::vector<std::string> violation_messages;

    std::map<unsigned int, std::size_t> surviving_id_counts;
    for (const VirtualExtruder& virtual_extruder : normalized_virtual_extruders) {
        ++surviving_id_counts[virtual_extruder.id];
    }

    for (const VirtualExtruder& virtual_extruder : virtual_extruders) {
        const auto it = surviving_id_counts.find(virtual_extruder.id);
        if (it == surviving_id_counts.end() || it->second == 0) {
            violation_messages.push_back(
                "Virtual extruder id "
                + std::to_string(virtual_extruder.id)
                + " was dropped by the normalization (malformed definition)."
            );
            continue;
        }

        --it->second;
    }

    std::set<unsigned int> seen_ids;
    for (const VirtualExtruder& virtual_extruder : normalized_virtual_extruders) {
        if (virtual_extruder.id < 1 || virtual_extruder.id > max_virtual_extruder_id) {
            violation_messages.push_back(
                "Virtual extruder id "
                + std::to_string(virtual_extruder.id)
                + " is outside the valid range 1.."
                + std::to_string(max_virtual_extruder_id)
                + "."
            );

            continue;
        }

        if (seen_ids.contains(virtual_extruder.id)) {
            violation_messages.push_back(
                "Virtual extruder id "
                + std::to_string(virtual_extruder.id)
                + " collides with another virtual extruder."
            );

            continue;
        }

        if (physical_slots != 0 && virtual_extruder.id <= physical_slots) {
            violation_messages.push_back(
                "Virtual extruder id "
                + std::to_string(virtual_extruder.id)
                + " falls inside the physical slot range (1.."
                + std::to_string(physical_slots)
                + ")."
            );

            continue;
        }

        seen_ids.insert(virtual_extruder.id);
    }

    for (const VirtualExtruder& virtual_extruder : normalized_virtual_extruders) {
        if (virtual_extruder.gradient.has_value()) {
            for (const VirtualExtruderGradientStop& stop : virtual_extruder.gradient->stops) {
                if (stop.extruder_id == 0 || stop.extruder_id > physical_slots) {
                    violation_messages.push_back(
                        "Virtual extruder id "
                        + std::to_string(virtual_extruder.id)
                        + " references extruder "
                        + std::to_string(stop.extruder_id)
                        + ", which is outside the physical slot range (1.."
                        + std::to_string(physical_slots)
                        + ")."
                    );

                    break;
                }
            }

            continue;
        }

        for (const VirtualExtruderComponent& component : virtual_extruder.components) {
            if (component.extruder_id == 0 || component.extruder_id > physical_slots) {
                violation_messages.push_back(
                    "Virtual extruder id "
                    + std::to_string(virtual_extruder.id)
                    + " references extruder "
                    + std::to_string(component.extruder_id)
                    + ", which is outside the physical slot range (1.."
                    + std::to_string(physical_slots)
                    + ")."
                );

                break;
            }
        }
    }

    if (physical_slots < 2 && !virtual_extruders.empty()) {
        violation_messages.emplace_back(
            "The printer needs at least two physical slots for virtual extruders."
        );
    }

    if (!violation_messages.empty()) {
        return tl::make_unexpected(fmt::to_string(fmt::join(violation_messages, "\n")));
    }

    write_virtual_extruders(*config_container, std::move(normalized_virtual_extruders));

    this->invoke_listeners<IVirtualExtrudersChangedListener>(
        [project_id, config_container_id](IVirtualExtrudersChangedListener* listener)
        { listener->on_virtual_extruders_changed(project_id, config_container_id); }
    );

    return {};
}

std::vector<ExtruderUsage> ExtruderInteractor::find_usages(
    SelectionId project_id,
    SelectionId config_container_id,
    const std::vector<bool>& enabled
) const
{
    const Project& project                  = m_workbench.project(project_id);
    const ConfigContainer& config_container = *project.find_config_container(config_container_id);
    const Domain::Preset::SelectedPreset& preset = config_container.selected_preset();
    const ConfigBox& print                       = preset.print.config_box();

    std::map<unsigned int, unsigned int> owners;
    for (unsigned int id = 1; id <= enabled.size(); ++id) {
        if (!enabled[id - 1]) {
            owners.emplace(id, id);
        }
    }

    std::map<unsigned int, ExtruderUsage> usages;
    for (const Domain::VirtualExtruder& mix : config_container.virtual_extruders()) {
        for (unsigned int id : Algorithms::VirtualExtruder::
                 expand_virtual_extruders_1based({mix.id}, config_container.virtual_extruders()))
        {
            if (id <= enabled.size() && !enabled[id - 1]) {
                owners.emplace(mix.id, id);
                usages[id].virtual_extruders.push_back(mix.id);
            }
        }
    }

    const auto add =
        [&](const std::set<unsigned int>& ids, auto ExtruderUsage::* refs, const auto& ref)
    {
        std::set<unsigned int> added;
        for (unsigned int id : ids) {
            const auto owner = owners.find(id);
            if (owner != owners.end() && added.insert(owner->second).second) {
                (usages[owner->second].*refs).push_back(ref);
            }
        }
    };

    const auto add_features = [&](const ConfigBox& box)
    {
        for (const ConfigItem& item : extruder_items(box)) {
            const auto owner = owners.find(static_cast<unsigned int>(item.get<int>()));
            if (owner == owners.end()) {
                continue;
            }
            std::vector<std::string>& features = usages[owner->second].features;
            if (std::ranges::find(features, item.name()) == features.end()) {
                features.push_back(item.name());
            }
        }
    };
    add_features(print);
    if (const auto* macros = std::get_if<Domain::MacroOverridesMapFDM>(&preset.macro_overrides)) {
        for (const Domain::MacroOverridesLayerFDM& layer : *macros | std::views::values) {
            add_features(layer.overrides);
        }
    }

    for (const Domain::ModelObject* object : project.model().objects) {
        const bool on_this_group = std::ranges::any_of(
            object->instances,
            [&](const Domain::ModelInstance* instance)
            {
                const Domain::BedRef& bed = instance->get_last_bed();
                return bed == Domain::BedRef{} || bed.config_container_id == config_container_id;
            }
        );
        if (!on_this_group) {
            continue;
        }

        const size_t object_id = object->id().id;
        add(extruders_of(object->object_settings),
            &ExtruderUsage::objects,
            Domain::ElementRef{object_id});
        for (const Domain::ModelVolume* volume : object->volumes) {
            const Domain::ElementRef volume_ref{object_id, 0, volume->id().id};
            add(extruders_of(volume->volume_settings), &ExtruderUsage::objects, volume_ref);
            add(painted_extruders(*volume), &ExtruderUsage::painted_volumes, volume_ref);
        }
        for (const auto& [range, settings] : object->layer_config_ranges) {
            add(extruders_of(settings),
                &ExtruderUsage::height_ranges,
                HeightRangeRef{object_id, range});
        }
    }

    for (const auto& bed : config_container.bed_instances()) {
        std::set<unsigned int> ids;
        if (bed->custom_gcode.has_value()) {
            for (const Domain::CustomGCode::Item& item : bed->custom_gcode->gcodes) {
                if (changes_extruder(item)) {
                    ids.insert(static_cast<unsigned int>(item.extruder));
                }
            }
        }
        add(ids,
            &ExtruderUsage::tool_change_beds,
            Domain::BedRef{config_container_id, bed->id().id});
    }

    std::vector<ExtruderUsage> result;
    for (auto& [extruder_id, usage] : usages) {
        usage.extruder_id = extruder_id;
        std::ranges::sort(
            usage.features,
            {},
            [&](const std::string& key) { return print.items.opt(key).def().order; }
        );
        result.push_back(std::move(usage));
    }
    return result;
}

std::vector<bool>
ExtruderInteractor::used_extruders(SelectionId project_id, SelectionId config_container_id) const
{
    const ConfigContainer& config_container =
        *m_workbench.project(project_id).find_config_container(config_container_id);

    std::vector<bool> used(physical_slot_count(config_container));
    for (const ExtruderUsage& usage : find_usages(project_id, config_container_id, used)) {
        used[usage.extruder_id - 1] = true;
        for (unsigned int id : Algorithms::VirtualExtruder::expand_virtual_extruders_1based(
                 usage.virtual_extruders,
                 config_container.virtual_extruders()
             ))
        {
            if (id <= used.size()) {
                used[id - 1] = true;
            }
        }
    }
    return used;
}

void ExtruderInteractor::enable_used_extruders(SelectionId project_id)
{
    for (const std::unique_ptr<ConfigContainer>& config_container :
         m_workbench.project(project_id).config_containers())
    {
        Domain::Preset::SelectedPreset& preset = config_container->mutable_selected_preset();
        if (!preset.enabled_extruders.empty()) {
            continue;
        }

        std::vector<bool> used = used_extruders(project_id, config_container->id().id);
        if (std::ranges::any_of(used | std::views::drop(1), std::identity{})) {
            preset.enabled_extruders = std::move(used);
        }
    }
}

void ExtruderInteractor::merge_extruders(
    SelectionId project_id,
    SelectionId config_container_id,
    const ExtruderTargets& targets,
    const std::vector<bool>& enabled
)
{
    using Domain::TriangleSelector::TriangleStateType;

    Project& project                  = m_workbench.project(project_id);
    ConfigContainer& config_container = *project.find_config_container(config_container_id);

    m_preset_interactor.set_enabled_extruders(enabled);
    const std::vector<ExtruderUsage> usages = find_usages(project_id, config_container_id, enabled);
    ExtruderTargets replacements            = make_replacements(usages, targets);

    VirtualExtruders mixes;
    for (VirtualExtruder mix : config_container.virtual_extruders()) {
        retarget(mix, replacements);
        const std::vector<unsigned int> left =
            Algorithms::VirtualExtruder::expand_virtual_extruders_1based({mix.id}, {mix});
        if (left.size() == 1) {
            replacements[mix.id] = left.front();
        } else {
            mixes.push_back(std::move(mix));
        }
    }
    mixes = Algorithms::VirtualExtruder::normalize_virtual_extruders(mixes);

    Domain::ElementRefs painted_volumes;
    for (const ExtruderUsage& usage : usages) {
        for (const std::string& key : usage.features) {
            const Domain::ConfigItem& item =
                config_container.selected_preset().print.config_box().items.opt(key);
            const auto target = replacements.find(static_cast<unsigned int>(item.get<int>()));
            if (target != replacements.end()) {
                m_preset_interactor
                    .set_item_value(item, Domain::ConfigValue{static_cast<int>(target->second)});
            }
        }
        for (const Domain::ElementRef& ref : usage.objects) {
            if (ref.has_volume()) {
                remap_extruders(
                    project.find_volume_by_id(ref.object_id, ref.volume_id)->volume_settings,
                    replacements
                );
            } else {
                remap_extruders(
                    project.find_object_by_id(ref.object_id)->object_settings,
                    replacements
                );
            }
        }
        for (const HeightRangeRef& ref : usage.height_ranges) {
            remap_extruders(
                project.find_object_by_id(ref.object_id)->layer_config_ranges.at(ref.range),
                replacements
            );
        }
        for (const Domain::BedRef& ref : usage.tool_change_beds) {
            Domain::CustomGCode::Info custom_gcode =
                *config_container.find_bed_instance(ref.instance_id).custom_gcode;
            remap_extruders(custom_gcode, replacements);
            m_scene_interactor.update_custom_gcode({project_id, ref.instance_id}, custom_gcode);
        }
        painted_volumes.insert(
            painted_volumes.end(),
            usage.painted_volumes.begin(),
            usage.painted_volumes.end()
        );
    }

    if (auto* macros = std::get_if<Domain::MacroOverridesMapFDM>(
            &config_container.mutable_selected_preset().macro_overrides
        ))
    {
        for (Domain::MacroOverridesLayerFDM& layer : *macros | std::views::values) {
            remap_extruders(layer.overrides, replacements);
        }
    }

    std::ranges::sort(painted_volumes);
    painted_volumes.erase(std::ranges::unique(painted_volumes).begin(), painted_volumes.end());
    std::map<TriangleStateType, TriangleStateType> painting_remap;
    for (const auto& [id, target] : replacements) {
        if (id < TRIANGLE_STATE_TYPE_COUNT) {
            painting_remap.emplace(
                static_cast<TriangleStateType>(id),
                static_cast<TriangleStateType>(target)
            );
        }
    }
    m_scene_interactor.modify_facets_annotations(
        painted_volumes,
        Domain::FacetsAnnotationKind::MultiMaterial,
        [&painting_remap](const Domain::ElementRef&, Domain::ModelVolume& volume)
        {
            Algorithms::TriangleSelector selector(volume.mesh());
            selector.deserialize(volume.mm_segmentation_facets.get_data(), false);
            selector.remap_states(painting_remap);

            volume.mm_segmentation_facets.set_data(selector.serialize());
            return true;
        }
    );

    if (mixes != config_container.virtual_extruders()) {
        write_virtual_extruders(config_container, std::move(mixes));
    }

    notify_virtual_extruders_changed(project_id, config_container_id);
}

void ExtruderInteractor::
    notify_virtual_extruders_changed(SelectionId project_id, SelectionId config_container_id)
{
    this->invoke_listeners<IVirtualExtrudersChangedListener>(
        [project_id, config_container_id](IVirtualExtrudersChangedListener* listener)
        { listener->on_virtual_extruders_changed(project_id, config_container_id); }
    );
}

void ExtruderInteractor::restore_virtual_extruders_after_undo(
    SelectionId project_id,
    SelectionId config_container_id,
    VirtualExtruders virtual_extruders,
    InvokeLaterBag& listener_notifications
)
{
    Project* project = m_workbench.find_project_by_id(project_id);
    if (project == nullptr) {
        return;
    }

    ConfigContainer* config_container = project->find_config_container(config_container_id);
    if (config_container == nullptr) {
        return;
    }

    write_virtual_extruders(*config_container, std::move(virtual_extruders));

    listener_notifications.add(
        [this, project_id, config_container_id]
        { this->notify_virtual_extruders_changed(project_id, config_container_id); }
    );
}

void ExtruderInteractor::adapt_to_printer(
    SelectionId project_id,
    SelectionId config_container_id,
    InvokeLaterBag& listener_notifications
)
{
    if (project_id == Domain::INVALID_ID || config_container_id == Domain::INVALID_ID) {
        return;
    }

    Project* project = m_workbench.find_project_by_id(project_id);
    if (project == nullptr) {
        return;
    }

    ConfigContainer* config_container = project->find_config_container(config_container_id);
    if (config_container == nullptr) {
        return;
    }

    if (config_container->virtual_extruders().empty()) {
        return;
    }

    const unsigned int slot_count = physical_slot_count(*config_container);

    // Only this group's objects, because the remap below shifts their paint along with the ids.
    std::vector<ModelObject*> group_objects;
    for (ModelObject* object : project->model().objects) {
        const bool on_this_group = std::ranges::any_of(
            object->instances,
            [config_container_id](const ModelInstance* instance)
            { return instance->get_last_bed().config_container_id == config_container_id; }
        );

        if (on_this_group) {
            group_objects.push_back(object);
        }
    }

    unsigned int lowest_id = std::numeric_limits<unsigned int>::max();
    for (const VirtualExtruder& virtual_extruder : config_container->virtual_extruders()) {
        lowest_id = std::min(lowest_id, virtual_extruder.id);
    }

    const unsigned int source_physical_count = lowest_id > 0 ? lowest_id - 1 : 0;

    VirtualExtruders remapped_definitions = config_container->virtual_extruders();
    Algorithms::VirtualExtruder::remap_virtual_extruders_on_import(
        group_objects,
        remapped_definitions,
        slot_count,
        source_physical_count
    );

    VirtualExtruders compatible_definitions =
        Algorithms::VirtualExtruder::compatible_virtual_extruders(remapped_definitions, slot_count);
    if (compatible_definitions == config_container->virtual_extruders()) {
        return;
    }

    if (compatible_definitions.size() < remapped_definitions.size()) {
        SPDLOG_WARN(
            "Dropped {} virtual extruder definitions incompatible with the newly selected printer.",
            remapped_definitions.size() - compatible_definitions.size()
        );
    }

    write_virtual_extruders(*config_container, std::move(compatible_definitions));

    listener_notifications.add(
        [this, project_id, config_container_id]
        { this->notify_virtual_extruders_changed(project_id, config_container_id); }
    );
}

void ExtruderInteractor::
    write_virtual_extruders(ConfigContainer& config_container, VirtualExtruders virtual_extruders)
{
    config_container.virtual_extruders() = std::move(virtual_extruders);
}

} // namespace Slic3r::Biz
