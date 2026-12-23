#pragma once

#include "Slic3r/Biz/ExtruderUsage.hpp"
#include "Slic3r/Biz/IVirtualExtrudersChangedListener.hpp"
#include "Slic3r/Biz/Platform/WithListeners.hpp"
#include "Slic3r/Biz/Preset/IPrinterChangeAdapter.hpp"
#include "Slic3r/Domain/SelectionId.hpp"
#include "Slic3r/Domain/VirtualExtruder.hpp"
#include "Slic3r/InvokeLaterBag.hpp"

#include <string>
#include <tl/expected.hpp>

namespace Slic3r::Domain {
class ConfigContainer;
class Workbench;
} // namespace Slic3r::Domain

namespace Slic3r::Biz::Preset {
class PresetInteractor;
} // namespace Slic3r::Biz::Preset

namespace Slic3r::Biz::Scene {
class SceneInteractor;
} // namespace Slic3r::Biz::Scene

namespace Slic3r::Biz {

/**
 * @brief Owns the virtual extruder definitions of every printer group and changes which
 * extruders a printer group uses.
 */
class ExtruderInteractor final :
    public Preset::IPrinterChangeAdapter,
    public WithListeners<IVirtualExtrudersChangedListener>
{
public:
    ExtruderInteractor(
        Domain::Workbench& workbench,
        Preset::PresetInteractor& preset_interactor,
        Scene::SceneInteractor& scene_interactor
    );

    /**
     * @brief Returns the current virtual extruder definitions of the given printer group.
     */
    const Domain::VirtualExtruders& virtual_extruders(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    ) const;

    /**
     * @brief Tells whether the 1-based extruder is enabled. A virtual extruder is enabled when
     * all the extruders it mixes are.
     */
    bool is_extruder_enabled(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        unsigned int extruder_id
    ) const;

    /**
     * @brief Replaces the whole virtual extruder list of a printer group.
     *
     * Normalizes the input, then runs the structural checks (unique ids, id inside the
     * valid range, id not inside the physical slot range), the component range check.
     * On any violation nothing is written.
     */
    tl::expected<void, std::string> set_virtual_extruders(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        const Domain::VirtualExtruders& virtual_extruders
    );

    /**
     * @brief Uses of every extruder that @p enabled turns off, extruders without a use left out.
     */
    std::vector<ExtruderUsage> find_usages(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        const std::vector<bool>& enabled
    ) const;

    /**
     * @brief One flag per extruder of the printer group, set for those the project uses.
     */
    std::vector<bool>
    used_extruders(Domain::SelectionId project_id, Domain::SelectionId config_container_id) const;

    /**
     * @brief Enables the extruders the project uses, in every printer group without stored flags.
     */
    void enable_used_extruders(Domain::SelectionId project_id);

    /**
     * @brief Enables the given extruders of the selected printer group and re-points whatever
     * uses a disabled one to its target.
     *
     * @param targets Targets of the disabled extruders, one without a target keeps its uses.
     */
    void merge_extruders(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        const ExtruderTargets& targets,
        const std::vector<bool>& enabled
    );

    void notify_virtual_extruders_changed(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    );

    void restore_virtual_extruders_after_undo(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        Domain::VirtualExtruders virtual_extruders,
        InvokeLaterBag& listener_notifications
    );

    /**
     * @brief Adapts the virtual extruders to the newly selected printer.
     */
    void adapt_to_printer(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        InvokeLaterBag& listener_notifications
    ) override;

private:
    /**
     * @brief The single place where the interactor writes into a config container.
     */
    static void write_virtual_extruders(
        Domain::ConfigContainer& config_container,
        Domain::VirtualExtruders virtual_extruders
    );

    Domain::Workbench& m_workbench;
    Preset::PresetInteractor& m_preset_interactor;
    Scene::SceneInteractor& m_scene_interactor;
};

} // namespace Slic3r::Biz
