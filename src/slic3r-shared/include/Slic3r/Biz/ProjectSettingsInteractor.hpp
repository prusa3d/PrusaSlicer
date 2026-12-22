#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "Slic3r/Biz/IColorsChangedListener.hpp"
#include "Slic3r/Biz/IMdb.hpp"
#include "Slic3r/Domain/Color.hpp"
#include "Slic3r/Biz/ISelectedConfigContainerChangedListener.hpp"
#include "Slic3r/Biz/ISlicingInputChangedListener.hpp"
#include "Slic3r/Biz/Platform/WithListeners.hpp"
#include "Slic3r/Biz/Preset/IPresetChangedListener.hpp"
#include "Slic3r/Domain/SelectionId.hpp"

namespace Slic3r::Domain {
class Workbench;
class ConfigContainer;
class IConfigPackFDMViewer;
} // namespace Slic3r::Domain

namespace Slic3r::Biz {

/**
 * @brief Everything WX::WipingDialog needs to populate itself, resolved in a single pass.
 */
struct WipingVolumesData {
    std::vector<double> matrix;
    std::vector<Domain::ColorRGB> extruder_colours;
    double printer_purging_volume = 0.;
    std::vector<double> filament_purging_multipliers;
    bool use_custom_matrix = false;
};

/**
 * @brief Manages per-config-container project settings, including the material slot color map
 *        (FFF extruder_colour, SLA resin_colour).
 *
 * Invariant: no stored color is ever an empty string once resolved.
 */
class ProjectSettingsInteractor :
    public ISelectedConfigContainerChangedListener,
    public Preset::IPresetChangedListener,
    public WithListeners<ISlicingInputChangedListener, IColorsChangedListener>
{
public:
    ProjectSettingsInteractor(Domain::Workbench& workbench, const IMdb& mdb);

    using ColorLoadCallback =
        std::function<std::optional<std::vector<std::string>>(const std::string&)>;
    using ColorSaveCallback =
        std::function<void(const std::string&, const std::vector<std::string>&)>;
    /** @brief Sets callbacks to load and save FFF slot colors by printer preset ID. */
    void set_color_persistence(ColorLoadCallback load_callback, ColorSaveCallback save_callback);

    /**
     * @brief Returns current colors for the given container (for initial UI population).
     * @return Empty vector if the container is not found.
     */
    std::vector<Domain::ColorRGB> get_colors(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    ) const;

    /**
     * @brief Returns the spool weight (filament_spool_weight, in grams) of the filament profile
     *        assigned to each material slot of the given container.
     * @return One value per slot, 0 for a slot whose profile has no spool weight. Empty vector if
     *         the container is not found or is not FFF.
     */
    std::vector<float> get_spool_weights(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    ) const;

    /**
     * @brief User explicitly picked a color for a slot.
     *
     * Stores the color in ProjectSettings. Passing an empty string
     * re-runs the priority chain.
     *
     * @param project_id          Project containing the config container.
     * @param config_container_id Container to update.
     * @param slot                0-based extruder slot index.
     * @param color               Hex color string (e.g. "#FF8000"), or empty.
     */
    void set_color_from_user(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        int slot,
        std::string color
    );

    /**
     * @brief Re-resolves the color of a slot via the priority chain
     *        (MDB → filament_colour preset → palette), discarding the current color.
     *
     * Use when the slot's material changed in a way that should override its current color,
     * e.g. when a material is selected from MDB. Unlike the reconcile step, which only fills
     * empty slots, this always overwrites the given slot.
     *
     * @param project_id          Project containing the config container.
     * @param config_container_id Container to update.
     * @param slot                0-based extruder slot index.
     */
    void reset_color_to_auto(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        int slot
    );

    /**
     * @brief Connect sync — updates each slot.
     *
     * @param project_id          Project containing the config container.
     * @param config_container_id Container to update.
     * @param colors              New colors for all slots. Must not contain empty strings.
     */
    void set_colors_from_connect(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        std::vector<std::string> colors
    );

    /**
     * @brief Returns everything WX::WipingDialog needs (matrix, colours, printer purging
     *        volume, filament multipliers, custom-matrix flag), resolving the config
     *        container and selected preset pack only once.
     * @return A default-constructed WipingVolumesData if the container is not found.
     */
    WipingVolumesData get_wiping_volumes_data(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    ) const;

    /**
     * @brief Stores the wipe tower purging volumes matrix and custom-matrix flag, as edited
     *        in WX::WipingDialog.
     */
    void set_wiping_volumes_data(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        std::vector<double> matrix,
        bool use_custom_matrix
    );

    /**
     * @name ISelectedConfigContainerChangedListener
     * @{
     */
    void on_selected_config_container_changed(
        Domain::SelectionId project_id,
        Domain::SelectionId container_id
    ) override;
    /** @} */

    /**
     * @name Preset::IPresetChangedListener
     * @{
     */
    void on_preset_selection_changed(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        Preset::PresetItemType type
    ) override;

    void on_config_container_selection_changed(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    ) override;
    /** @} */

    /**
     * @brief Returns the hardcoded palette color for the given slot index.
     *
     * Deterministic, never returns an empty string.
     */
    static std::string palette_color(int slot);

    /**
     * @brief Returns the spool weight (filament_spool_weight, in grams) of each filament slot of
     *        the config pack, in the slot order.
     * @return One value per slot, 0 for a filament without a spool weight.
     */
    static std::vector<float> spool_weights(const Domain::IConfigPackFDMViewer& config_pack);

private:
    /**
     * @brief Resolve a color for a slot via the priority chain.
     *
     * Priority: MDB (via uuid) → material preset color (filament_colour / material_colour)
     *           → hardcoded palette.
     * Never returns an empty string.
     *
     * @param project_id          Project containing the config container.
     * @param config_container_id Config container to query.
     * @param slot                0-based extruder slot index.
     * @param filament_uuid       Optional MDB UUID for the material in this slot.
     */
    std::string resolve_auto_color(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        int slot,
        std::string_view filament_uuid = {}
    ) const;

    /**
     * @brief Read the material preset color (filament_colour / material_colour) for the slot.
     * @return Empty string if no preset is loaded for the slot.
     */
    std::string preset_color(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        int slot
    ) const;

    /**
     * @brief Return the number of extruder slots for the given config container.
     * @return 0 if not found or not FDM.
     */
    int
    extruder_count(Domain::SelectionId project_id, Domain::SelectionId config_container_id) const;

    /**
     * @brief Resolve a config container by project + container id in one lookup.
     * @return nullptr if the project or container is not found.
     */
    Domain::ConfigContainer* find_config_container(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    );
    const Domain::ConfigContainer* find_config_container(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    ) const;

    /**
     * @brief Load stored colors from ProjectSettings, reconcile length with extruder count,
     *        and notify listeners.
     */
    void
    load_and_reconcile(Domain::SelectionId project_id, Domain::SelectionId config_container_id);

    /**
     * @brief Write the color vector back to the ProjectSettings of
     *        the config container and notify listeners.

     */
    void store_and_notify(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        std::vector<std::string> colors
    );
    void persist_colors(Domain::SelectionId project_id, Domain::SelectionId config_container_id);

    Domain::Workbench& m_workbench;
    const IMdb& m_mdb;
    ColorLoadCallback m_color_load_callback;
    ColorSaveCallback m_color_save_callback;
    std::map<std::pair<Domain::SelectionId, Domain::SelectionId>, std::string>
        m_printer_ids_by_container;
};

} // namespace Slic3r::Biz
