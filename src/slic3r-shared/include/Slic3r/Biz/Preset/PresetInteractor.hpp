#pragma once

#include <functional>
#include <map>
#include <tuple>
#include <unordered_map>
#include <vector>

#include <tl/expected.hpp>

#include "Slic3r/Domain/Workbench.hpp"

#include "Slic3r/Biz/ISlicingInputChangedListener.hpp"
#include "Slic3r/InvokeLaterBag.hpp"
#include "Slic3r/Biz/ISelectedConfigContainerChangedListener.hpp"
#include "Slic3r/Biz/Platform/WithListeners.hpp"
#include "Slic3r/Biz/Preset/PresetInteractorProjectContext.hpp"
#include "Slic3r/Biz/Preset/IO/PresetSelectionState.hpp"
#include "Slic3r/Biz/Preset/PresetDiffOperation.hpp"
#include "Slic3r/Biz/Preset/PreferredMaterialTypes.hpp"
#include "Slic3r/Biz/Preset/PresetSelectionConfig.hpp"
#include "Slic3r/Biz/Preset/IPresetDialogManager.hpp"
#include "Slic3r/Biz/Preset/IMacroOverridesChangedListener.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/ConfigBoxInteractor.hpp"
#include "Slic3r/Biz/PrintToolConfigBoxInteractor.hpp"
#include "Slic3r/Biz/OverridableCBIObservableList.hpp"
#include "Slic3r/Biz/ObjectSettingsInteractor.hpp"
#include "Slic3r/Biz/Preset/IPresetVisualGetter.hpp"
#include "Slic3r/Biz/ObservableListWithSelection.hpp"
#include "Slic3r/Biz/Preset/ProjectPresetView.hpp"
#include "Slic3r/Biz/IConfigBoxSetter.hpp"

namespace Slic3r::Biz {
class BackupStore;
} // namespace Slic3r::Biz

namespace Slic3r::Biz::Slicing {
class SlicingInteractor;
} // namespace Slic3r::Biz::Slicing

namespace Slic3r::Biz::Preset {

// Minimal interface used by NameValidator to query existing preset names.
class IPresetNameProvider
{
public:
    virtual ~IPresetNameProvider() = default;

    virtual Domain::Preset::PresetNames get_all_vendor_preset_names(
        Domain::Preset::PresetKind kind,
        const std::optional<std::string>& vendor_id = std::nullopt
    ) const = 0;

    virtual boost::filesystem::path
    selected_user_preset_path(Domain::Preset::PresetKind kind, const std::string& preset_name) const = 0;
};

class IPresetChangedListener;
class IMatDbLinkChecker;
class IPrinterChangeAdapter;

class PresetInteractor;

struct PresetItem
{
    std::string id;
    std::string name;
    std::string hw_printer_config_id;
    std::string hw_printer_config_name;
    Domain::Preset::PresetOrigin origin;
    bool hw_printer_config_runtime_only;

    bool preset_runtime_only() const;
    std::string ui_preset_name() const;
    std::string ui_hw_config_name() const;
};

using PresetItemObservableList         = ObservableListWithSelection<PresetItem>;
using PresetItemCompoundObservableList = MutableBatchObservableList<PresetItemObservableList>;

using ToolConfigItemObservableList = ObservableListWithSelection<Domain::Preset::HwToolConfigDef>;
using ToolConfigItemCompoundObservableList =
    MutableBatchObservableList<ToolConfigItemObservableList>;

using SheetConfigItemObservableList = ObservableListWithSelection<Domain::Preset::HwSheetConfigDef>;

using PresetsSwitchStates = Biz::Preset::IPresetDialogManager::PresetsSwitchStates;

using KeySet = std::set<std::string>;

/// Whether the tools of a printer configuration can print together.
enum class HwConfigValidity
{
    /// No preset matches the configuration.
    NoPresets,
    /// Every print preset misses some tool.
    NoCommonPrint,
    Valid
};

/**
 * Presets evaluated for a hw config which isn't stored in the preset bundle yet,
 * i.e. what PresetInteractor::select_external_printer_config() would store for it.
 */
struct NewHwConfigPresets
{
    Domain::Preset::HwPrinterConfig hw_config;
    /// The only entry is for hw_config.id; in the shape read by the preset project views.
    Domain::Preset::EvaluatedPrinterPresets evaluated_presets;
};

/**
 * @brief What PresetInteractor::remove_user_preset() does with the selected user printer, print
 * or material preset. It is made by PresetInteractor::user_preset_removal_plan().
 */
struct UserPresetRemovalPlan
{
    enum class Status
    {
        Removable,
        /// The selected preset isn't a user printer, print or material preset.
        NotUserPreset,
        /// The file of the preset contains other presets too, only whole files are removed.
        FileShared,
        /// There is no other preset to select instead of the removed one.
        NoReplacement
    };

    Status status{Status::NotUserPreset};
    /// Kind of the preset to remove, of the technology of the selected printer.
    Domain::Preset::PresetKind kind{Domain::Preset::PresetKind::FdmPrinter};
    std::string id;
    std::string root_id;
    std::string name;
    /**
     * Id of the preset to select instead of the removed one per slot index: all the slots
     * the removed preset is selected in for a material, the only slot 0 for a printer or print.
     * An id is empty if there is no preset to select in the slot (Status::NoReplacement).
     */
    std::map<size_t, std::string> ids_to_select;
    /// True if another config container (of any project) uses the preset too. The removed
    /// preset is kept there as a project (runtime) preset.
    bool used_in_other_config_containers{false};

    bool is_removable() const { return status == Status::Removable; }
};

/**
 * Manipulates presets associated with config containers.
 */
class PresetInteractor final :
    public ISelectedProjectChangedListener,
    public ISelectedConfigContainerChangedListener,
    public WithListeners<
        IPresetChangedListener,
        ISlicingInputChangedListener,
        IMacroOverridesChangedListener>,
    public IPresetNameProvider,
    public IConfigBoxSetter,
    public IPresetVisualGetter
{
public:
    PresetInteractor(
        Domain::Workbench& workbench,
        Scene::SceneInteractor& scene_interactor,
        BackupStore& backup_store,
        Slicing::SlicingInteractor& slicing_interactor
    );

    PresetInteractor(PresetInteractor&&) = default;

    /**
     * @brief Loads the preset bundle, replacing the one loaded before.
     *
     * The last selection is the printer configuration and the presets, as a whole, selected
     * after the latest of these: a select_...() call with its `user` argument set, a saved
     * user preset, a removed user preset. Other changes of the selection do not count. New
     * projects get the last selection; without any, the default printer configuration and
     * presets.
     *
     * With IO::BundlePaths::persist_last_selection set, the last selection is loaded from
     * IO::BundlePaths::last_selection_path by the first call and stored there whenever it
     * changes; a selection, which was only loaded, is not written back.
     *
     * The loaded printer configuration is matched with the preset bundle; the loaded selection
     * is dropped when its configuration is not usable with the bundle. The loaded printer,
     * print, tool and material presets are used, each one when the preset bundle has it.
     */
    void load_preset_bundle(const IO::BundlePaths& paths);
    using MaterialSelectionLoadCallback =
        std::function<std::optional<std::vector<std::string>>(const std::string&)>;
    using MaterialSelectionSaveCallback =
        std::function<void(const std::string&, const std::vector<std::string>&)>;
    /** @brief Sets callbacks to load and save material preset IDs by printer preset ID. */
    void set_material_selection_persistence(
        MaterialSelectionLoadCallback load_callback,
        MaterialSelectionSaveCallback save_callback
    );
    /** @brief Whether saved material selections exist for a printer preset. */
    bool has_persisted_material_selection(const std::string& printer_preset_id) const;
    /** @brief Restore saved printer materials once per container in a newly loaded project. */
    void restore_persisted_materials_for_loaded_project(Domain::SelectionId project_id);
    bool can_save_user_preset() const;

    void save_user_preset(
        Domain::Preset::PresetKind kind,
        size_t slot_index
    );
    void save_user_tool_print_presets();

    /**
     * @brief Returns true if the selected printer, print or material (in @p slot_index) preset
     * is a user preset, i.e. it can be removed by remove_user_preset().
     * @note Tool print presets aren't removable, false is returned for them.
     */
    bool is_user_preset_selected(Domain::Preset::PresetKind kind, size_t slot_index) const;
    /**
     * @brief Plans the removal of the selected printer, print or material (in @p slot_index)
     * preset: whether it can be removed and which preset is selected instead of it. That is
     * the system preset it was saved from if it is in the list of the presets, otherwise
     * the first system preset of the list, otherwise the first other preset of the list.
     */
    UserPresetRemovalPlan user_preset_removal_plan(
        Domain::Preset::PresetKind kind,
        size_t slot_index
    ) const;
    /**
     * @brief Returns true if @p plan is removable and still fits the selection: the preset is
     * selected in all the slots of the plan and it is stored in the preset bundle.
     */
    bool is_user_preset_removal_plan_valid(const UserPresetRemovalPlan& plan) const;
    /**
     * @brief Removes the user preset according to @p plan: deletes its file and selects
     * the presets of the plan instead (for a material, in all the slots the removed one is
     * selected in). The other config containers which use the removed preset keep it as
     * a project (runtime) preset.
     *
     * @note The caller is responsible for asking the user to confirm the removal and for
     * resolving the unsaved changes by PresetSelectionCheck::can_remove_user_preset() first.
     * @return False if the preset wasn't removed: the plan isn't valid (see
     * is_user_preset_removal_plan_valid()) or the file of the preset couldn't be removed.
     * The preset stays selected then and the resolved unsaved changes are dropped.
     */
    bool remove_user_preset(const UserPresetRemovalPlan& plan);

    const PresetInteractorConfigContainerContext& config_container_context(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    ) const;

    /**
     * @brief Load selected_preset from 3MF. This function makes sure the hw_configs and presets
     * stored there are loaded into (runtime) bundle with deduplication and all relevant IDs
     * are unique.
     * @param project_id An ID of the project
     * @param selected_preset Config container preset to load.
     * @note The ID of selected_preset's hw_config may change if it collides with already existing
     * having different values (config changed without changing its ID).
     * @return Success indication or error message bundled in `tl::expected<void, std::string>`
     */
    tl::expected<void, std::string> load_selected_preset_from_3mf(
        Domain::SelectionId project_id,
        Domain::Preset::SelectedPreset& selected_preset
    );

    void load_vendor_bundle_from_3mf(Domain::SelectionId project_id, Domain::Preset::VendorBundles&& vendor_bundles);

    const PresetInteractorConfigContainerContext& selected_config_container_context() const;

    PresetInteractorConfigContainerContext& initialize_config_container_context(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    );
    void initialize_config_container_with_default(Domain::ConfigContainer& cc);
    void initialize_config_container_with_selected(Domain::ConfigContainer& cc);

    const Domain::Preset::HwPrinterConfig& current_printer_config() const;
    const Domain::Preset::EvaluatedPrinterPreset::Preset& current_printer_preset() const;
    const Domain::Preset::SelectedPreset& selected_printer_preset() const;
    SelectedPresetIds selected_preset_ids() const;

    /**
     * @brief Returns ids of presets selected after select_printer_preset()
     * (or after select_print_preset(), when @p print_id is set). Doesn't modify any state.
     *
     * Not selected print/tool/material presets are chosen by the same rule as when their lists
     * are refilled: keep the old one (by id, or by name and origin), otherwise the default one
     * from the parent preset, otherwise the first one.
     * @param print_id  Explicitly selected print preset; chosen by the rule above when empty.
     * @param material_types  Material types preferred over the rule above.
     */
    SelectedPresetIds get_preset_ids_after_selection(
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_id                 = {},
        const PreferredMaterialTypes& material_types = {}
    ) const;
    /**
     * @brief Same as above, but for a hw config which isn't stored yet
     * (see evaluate_new_hw_config()).
     */
    SelectedPresetIds get_preset_ids_after_selection(
        const NewHwConfigPresets& new_presets,
        const std::string& printer_preset_id,
        const std::string& print_id                 = {},
        const PreferredMaterialTypes& material_types = {}
    ) const;

    /** @brief Printer presets evaluated for hw configs of the preset bundle. */
    const Domain::Preset::EvaluatedPrinterPresets& evaluated_presets() const;
    /** @brief Presets loaded at runtime (i.e. coming from 3MF file) of the selected project. */
    const RuntimePresets& selected_runtime_presets() const;

    PresetItemObservableList& printer_configs()
    {
        return m_printer_configs;
    }

    PresetItemObservableList& printer_presets()
    {
        return m_printer_presets;
    }

    const PresetItemObservableList& printer_presets() const
    {
        return m_printer_presets;
    }

    PresetItemObservableList& print_presets()
    {
        return m_print_presets;
    }

    const PresetItemObservableList& print_presets() const
    {
        return m_print_presets;
    }

    PresetItemCompoundObservableList& tool_presets()
    {
        return m_tool_print_presets;
    }

    const PresetItemCompoundObservableList& tool_presets() const
    {
        return m_tool_print_presets;
    }

    PresetItemCompoundObservableList& material_presets()
    {
        return m_material_presets;
    }

    const PresetItemCompoundObservableList& material_presets() const
    {
        return m_material_presets;
    }

    ToolConfigItemCompoundObservableList& tool_items()
    {
        return m_tool_items;
    }

    const ToolConfigItemCompoundObservableList& tool_items() const
    {
        return m_tool_items;
    }

    SheetConfigItemObservableList& sheet_items()
    {
        return m_sheet_items;
    }

    const SheetConfigItemObservableList& sheet_items() const
    {
        return m_sheet_items;
    }

    ObjectSettingsInteractor& object_settings_interactor() {
        return m_object_settings_interactor;
    }

    const ObjectSettingsInteractor& object_settings_interactor() const {
        return m_object_settings_interactor;
    }

    /**
     * @brief Selects the printer config with the printer preset that
     * printer_preset_id_for_hw_config() chooses for it.
     *
     * @param material_types  Material types preferred when material presets are selected.
     * @param user True when the user asked for it, the backup of the project is then invalidated.
     */
    void select_printer_config(
        const std::string& printer_hw_config_id,
        const PreferredMaterialTypes& material_types = {},
        bool user = false
    );
    /**
     * @brief Returns id of the printer preset which select_printer_config() selects
     * for @p hw_config_id: the one with the short name of the selected printer preset,
     * otherwise the first system one.
     */
    std::string printer_preset_id_for_hw_config(const std::string& hw_config_id) const;
    /** @brief Same as above, but chosen from @p printer_presets. */
    std::string
    printer_preset_id_for_hw_config(const PrinterPresetProjectView& printer_presets) const;

    /**
     * @param user - set this to true if action came from user (e.g. clicking a button)
     * so this would invalidate Project in a BackupStore and make the selection the last
     * selected one, see load_preset_bundle()
     */
    void select_printer_preset(
        const std::string& printer_hw_config_id,
        const std::string& printer_preset_id,
        bool user = false
    );
    /**
     * @param user - set this to true if action came from user (e.g. clicking a button)
     * so this would invalidate Project in a BackupStore and make the selection the last
     * selected one, see load_preset_bundle()
     */
    void select_print_preset(const std::string& id, bool user = false);
    /**
     * @param user - set this to true if action came from user (e.g. clicking a button)
     * so this would invalidate Project in a BackupStore and make the selection the last
     * selected one, see load_preset_bundle()
     */
    void select_tool_print_preset(size_t tool_index, const std::string& id, bool user = false);
    /**
     * @param user - set this to true if action came from user (e.g. clicking a button)
     * so this would invalidate Project in a BackupStore and make the selection the last
     * selected one, see load_preset_bundle()
     */
    void select_material_preset(size_t material_index, const std::string& id, bool user = false, const std::optional<std::string>& matdb_uuid = std::nullopt);
    /**
     * @param user - set this to true if action came from user (e.g. clicking a button)
     * so this would invalidate Project in a BackupStore and make the selection the last
     * selected one, see load_preset_bundle()
     */
    bool select_printer_tool_item(size_t tool_index, const std::string& id, bool user = false);
    /**
     * @param user - set this to true if action came from user (e.g. clicking a button)
     * so this would invalidate Project in a BackupStore and make the selection the last
     * selected one, see load_preset_bundle()
     */
    bool select_printer_sheet(const std::string& id, bool user = false);

    void set_material_matdb_uuid(size_t material_index, const std::string& uuid);

    /// @brief Sets which material slots are enabled, at least one has to be.
    void set_enabled_extruders(const std::vector<bool>& enabled);

    /**
     * @brief Tells whether some print preset of the selected printer preset can print with all
     * the given material slots at once.
     */
    bool has_common_print_preset(const std::vector<bool>& enabled) const;

    /**
     * @brief Disables, in every config container of a loaded project, the enabled material slots
     * its print preset cannot print, or which share no print preset with the enabled ones before
     * them. Listeners are told.
     */
    void disable_uncombinable_extruders(Domain::SelectionId project_id);

    using ConfigItemModifyFn = std::function<void(Domain::ConfigItem&)>;

    void set_preset_value(
        Domain::ConfigLocation location,
        int element_idx,
        const std::string& name,
        ConfigItemModifyFn modify_fn
    );

    Domain::Preset::PresetNames get_all_vendor_preset_names(
        Domain::Preset::PresetKind kind,
        const std::optional<std::string>& vendor_id = std::nullopt
    ) const override;

    virtual boost::filesystem::path selected_user_preset_path(
        Domain::Preset::PresetKind kind,
        const std::string& preset_name
    ) const override;

    void on_selected_project_changed(size_t index) override;
    void on_selected_config_container_changed(
        Domain::SelectionId project_id,
        Domain::SelectionId container_id
    ) override;

    HwConfigValidity
    validate_external_hw_config(const Domain::Preset::HwPrinterConfig& hw_config) const;

    /**
     * @brief Find or create appropriate full hw config for given external one and select it
     * @param printer External hw config
     * @param material_types  Material types preferred when material presets are selected.
     * @param user  Set this to true if the action came from the user: the selection becomes
     * the last selected one, see load_preset_bundle().
     * @return void or error message why full hw config creation failed.
     */
    tl::expected<void, std::string> select_external_printer_config(
        const Domain::Preset::HwPrinterConfig& printer,
        const PreferredMaterialTypes& material_types = {},
        bool user = false
    );
    /**
     * @brief Returns id of an existing hw config which select_external_printer_config() selects
     * for @p printer, or std::nullopt if a new hw config would be created.
     */
    std::optional<std::string> find_external_printer_config(
        const Domain::Preset::HwPrinterConfig& printer
    ) const;
    /**
     * @brief Evaluates presets of @p hw_config, which isn't stored in the preset bundle yet,
     * i.e. what select_external_printer_config() stores for a new hw config.
     * Doesn't modify any state.
     * @return std::nullopt if select_external_printer_config() fails for @p hw_config
     *         (no printer presets, or no system one).
     */
    std::optional<NewHwConfigPresets> evaluate_new_hw_config(
        const Domain::Preset::HwPrinterConfig& hw_config
    ) const;

    /**
     * @brief Create full hw config from the preset bundle for given external one
     * @param printer External hw config
     * @return Full hw config or error message why its creation failed.
     */
    tl::expected<Domain::Preset::HwPrinterConfig, std::string> evaluate_external_printer_config(
        const Domain::Preset::HwPrinterConfig& printer
    ) const;

    /**
     * @brief Human readable summary of hw config
     * @param hw_config Hw config to describe
     * @return "Printer model / Tools / Sheet / Feeders", missing parts are skipped.
     */
    std::string ui_hw_config_summary(const Domain::Preset::HwPrinterConfig& hw_config) const;

    ConfigBoxInteractor& printer_cbi();
    PrintToolConfigBoxInteractor& print_tool_cbi();
    OverridableCBIObservableList& material_cbi_list();
    const OverridableCBIObservableList& material_cbi_list() const;

    const Domain::ConfigValue* get_override_original_value(const Domain::ConfigItem& item, size_t index = 0) const override;

    void discard_item_changes(const Domain::ConfigItem& item, size_t index = 0) override;

    void set_item_value(
        const Domain::ConfigItem& item,
        const Domain::ConfigValue& value,
        const std::vector<size_t>& indexes = {0}
    ) override;

    void set_item_override(const Domain::ConfigItem& item, bool enable, size_t index = 0) override;

    /// Replaces the macro overrides layer of the given id, or removes it when `layer` is empty.
    void set_macro_overrides(
        const std::string& id,
        std::optional<Domain::MacroOverridesLayerFDM> layer
    );

    template <typename T>
    using ConstRefBoolPair = std::pair<std::reference_wrapper<const T>, bool>;
    template <typename T>
    using ConstPtrBoolPair = std::pair<const T*, bool>;

    [[nodiscard]] ConstRefBoolPair<Domain::Preset::VendorBundle>
    get_vendor_bundle(Domain::SelectionId project_id, const std::string& vendor_id) const;
    [[nodiscard]] ConstPtrBoolPair<Domain::Preset::VendorBundle>
    get_vendor_bundle_unsafe(Domain::SelectionId project_id, const std::string& vendor_id) const;

    [[nodiscard]] ConstRefBoolPair<Domain::Preset::HwPrinterConfig>
    get_printer_config(Domain::SelectionId project_id, const std::string& hw_config_id) const;
    [[nodiscard]] ConstPtrBoolPair<Domain::Preset::HwPrinterConfig>
    get_printer_config_unsafe(Domain::SelectionId project_id, const std::string& hw_config_id) const;
    [[nodiscard]] ConstRefBoolPair<Domain::Preset::EvaluatedPrinterPreset::Preset>
    get_printer_preset(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id
    ) const;
    [[nodiscard]] ConstPtrBoolPair<Domain::Preset::EvaluatedPrinterPreset::Preset>
    get_printer_preset_unsafe(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id
    ) const;
    [[nodiscard]] const Domain::Preset::EvaluatedPrinterPreset::Preset*
    get_printer_system_preset(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id
    ) const;
    const std::string* get_printer_system_preset_id(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id
    ) const;
    [[nodiscard]] ConstRefBoolPair<Domain::Preset::EvaluatedPrintPreset::Preset> get_print_preset(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_id
    ) const;
    [[nodiscard]] ConstPtrBoolPair<Domain::Preset::EvaluatedPrintPreset::Preset> get_print_preset_unsafe(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_id
    ) const;
    [[nodiscard]] const Domain::Preset::EvaluatedPrintPreset::Preset* get_print_system_preset(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_id
    ) const;
    const std::string* get_print_system_preset_id(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_id
    ) const;

    [[nodiscard]] ConstRefBoolPair<Domain::Preset::EvaluatedToolPrintPreset::Preset>
    get_tool_print_preset(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t tool_index,
        const std::string& tool_print_preset_id
    ) const;
    [[nodiscard]] ConstPtrBoolPair<Domain::Preset::EvaluatedToolPrintPreset::Preset>
    get_tool_print_preset_unsafe(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t tool_index,
        const std::string& tool_print_preset_id
    ) const;
    [[nodiscard]] const Domain::Preset::EvaluatedToolPrintPreset::Preset*
    get_tool_print_system_preset(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t tool_index,
        const std::string& tool_print_preset_id
    ) const;
    const std::string* get_tool_print_system_preset_id(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t tool_index,
        const std::string& tool_print_preset_id
    ) const;

    [[nodiscard]] ConstRefBoolPair<Domain::Preset::EvaluatedMaterialPreset::Preset>
    get_material_preset(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t slot_index,
        const std::string& material_preset_id
    ) const;
    [[nodiscard]] ConstPtrBoolPair<Domain::Preset::EvaluatedMaterialPreset::Preset>
    get_material_preset_unsafe(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t slot_index,
        const std::string& material_preset_id
    ) const;
    [[nodiscard]] const Domain::Preset::EvaluatedMaterialPreset::Preset*
    get_material_system_preset(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t slot_index,
        const std::string& material_preset_id
    ) const;
    const std::string* get_material_system_preset_id(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t slot_index,
        const std::string& material_preset_id
    ) const;

    [[nodiscard]] ConstRefBoolPair<Domain::Preset::HwPrinterConfig> get_printer_config(
        const std::string& hw_config_id
    ) const
    {
        return get_printer_config(m_selected_project_id, hw_config_id);
    }

    [[nodiscard]] ConstRefBoolPair<Domain::Preset::EvaluatedPrinterPreset::Preset>
    get_printer_preset(const std::string& hw_config_id, const std::string& printer_preset_id) const
    {
        return get_printer_preset(m_selected_project_id, hw_config_id, printer_preset_id);
    }

    [[nodiscard]] ConstRefBoolPair<const Domain::Preset::EvaluatedPrintPreset::Preset>
    get_print_preset(
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_id
    ) const
    {
        return get_print_preset(m_selected_project_id, hw_config_id, printer_preset_id, print_id);
    }

    [[nodiscard]] ConstRefBoolPair<Domain::Preset::EvaluatedToolPrintPreset::Preset>
    get_tool_print_preset(
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t tool_index,
        const std::string& tool_print_preset_id
    ) const
    {
        return get_tool_print_preset(
            m_selected_project_id,
            hw_config_id,
            printer_preset_id,
            print_preset_id,
            tool_index,
            tool_print_preset_id
        );
    }

    [[nodiscard]] ConstRefBoolPair<Domain::Preset::EvaluatedMaterialPreset::Preset>
    get_material_preset(
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t slot_index,
        const std::string& material_preset_id
    ) const
    {
        return get_material_preset(
            m_selected_project_id,
            hw_config_id,
            printer_preset_id,
            print_preset_id,
            slot_index,
            material_preset_id
        );
    }

    [[nodiscard]] HwPrinterConfigProjectView get_printer_configs_view(Domain::SelectionId project_id) const;

    [[nodiscard]] PrinterPresetProjectView
    get_printer_presets_view(Domain::SelectionId project_id, const std::string& hw_config_id) const;

    [[nodiscard]] PrintPresetProjectView get_print_presets_view(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id
    ) const;

    [[nodiscard]] ToolPrintPresetProjectView get_tool_print_presets_view(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t tool_index
    ) const;

    [[nodiscard]] MaterialPresetProjectView get_material_presets_view(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t slot_index
    ) const;

    /**
     * @brief Get iterator-like view over hw printer configs.
     * @return For-range iterable of `std::pair<std::ref_wrapper<HwPrinterConfig>, bool>`
     * where the bool indicates if it is a runtime hw config.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_printer_configs(...)) {
     *     const auto& hw_config = ref.get();
     *     // do stuff with hw_config and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto get_printer_configs(Domain::SelectionId project_id) const
    {
        return get_printer_configs_view(project_id).items();
    }

    /**
     * @brief Get iterator-like view over printer presets.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedPrinterPreset::Preset&>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_printer_presets(...)) {
     *     const auto& printer_preset = ref.get();
     *     // do stuff with printer_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto
    get_printer_presets(Domain::SelectionId project_id, const std::string& hw_config_id) const
    {
        return get_printer_presets_view(project_id, hw_config_id).items();
    }

    /**
     * @brief Get iterator-like view over print presets.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedPrintPreset::Preset&>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_print_presets(...)) {
     *     const auto& print_preset = ref.get();
     *     // do stuff with print_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto get_print_presets(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id
    ) const
    {
        return get_print_presets_view(project_id, hw_config_id, printer_preset_id).items();
    }

    /**
     * @brief Get iterator-like view over tool-print presets.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedToolPrintPreset::Preset&>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_tool_print_presets(...)) {
     *     const auto& tool_print_preset = ref.get();
     *     // do stuff with tool_print_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto get_tool_print_presets(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t tool_index
    ) const
    {
        return get_tool_print_presets_view(
                   project_id,
                   hw_config_id,
                   printer_preset_id,
                   print_preset_id,
                   tool_index
        )
            .items();
    }

    /**
     * @brief Get iterator-like view over material presets.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedMaterialPreset::Preset&>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_material_presets(...)) {
     *     const auto& material_preset = ref.get();
     *     // do stuff with material_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto get_material_presets(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t slot_index
    ) const
    {
        return get_material_presets_view(
                   project_id,
                   hw_config_id,
                   printer_preset_id,
                   print_preset_id,
                   slot_index
        )
            .items();
    }

    /**
     * @brief Get iterator-like view over hw printer configs for selected project.
     * @return For-range iterable of `std::pair<std::ref_wrapper<HwPrinterConfig>, bool>`
     * where the bool indicates if it is a runtime hw config.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_printer_configs(...)) {
     *     const auto& hw_config = ref.get();
     *     // do stuff with hw_config and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto get_printer_configs() const
    {
        return get_printer_configs(m_selected_project_id);
    }

    /**
     * @brief Get iterator-like view over printer presets for selected project.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedPrinterPreset::Preset&>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_printer_presets(...)) {
     *     const auto& printer_preset = ref.get();
     *     // do stuff with printer_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto get_printer_presets(const std::string& hw_config_id) const
    {
        return get_printer_presets(m_selected_project_id, hw_config_id);
    }

    /**
     * @brief Get iterator-like view over print presets for selected project.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedPrintPreset::Preset&>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_print_presets(...)) {
     *     const auto& print_preset = ref.get();
     *     // do stuff with print_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto
    get_print_presets(const std::string& hw_config_id, const std::string& printer_preset_id) const
    {
        return get_print_presets(m_selected_project_id, hw_config_id, printer_preset_id);
    }

    /**
     * @brief Get iterator-like view over tool-print presets for selected project.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedToolPrintPreset::Preset&>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_tool_print_presets(...)) {
     *     const auto& tool_print_preset = ref.get();
     *     // do stuff with tool_print_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto get_tool_print_presets(
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t tool_index
    ) const
    {
        return get_tool_print_presets(
            m_selected_project_id,
            hw_config_id,
            printer_preset_id,
            print_preset_id,
            tool_index
        );
    }

    /**
     * @brief Get iterator-like view over material presets for selected project.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedMaterialPreset::Preset&>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_material_presets(...)) {
     *     const auto& material_preset = ref.get();
     *     // do stuff with material_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto get_material_presets(
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t slot_index
    ) const
    {
        return get_material_presets(
            m_selected_project_id,
            hw_config_id,
            printer_preset_id,
            print_preset_id,
            slot_index
        );
    }

    bool is_tool_material_preset_selected_and_dirty(
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        const std::string& tool_material_preset_id,
        size_t slot_index) const;

    void discard_selected_printer_preset_changes();
    void discard_selected_print_preset_changes();
    void discard_selected_tool_print_preset_changes(size_t tool_index);
    void discard_selected_tool_material_preset_changes(size_t slot_index);

    void set_dialog_manager(IPresetDialogManager* dialog_manager) {
        m_dialog_manager = dialog_manager;
    }

    IPresetDialogManager* dialog_manager() {
        return m_dialog_manager;
    }

    /** @brief Sets the checker used to drop MatDB links not matching newly selected materials. */
    void set_matdb_link_checker(IMatDbLinkChecker* matdb_link_checker) {
        m_matdb_link_checker = matdb_link_checker;
    }

    /** @brief Sets the adapter called when another printer gets selected. */
    void set_printer_change_adapter(IPrinterChangeAdapter* printer_change_adapter)
    {
        m_printer_change_adapter = printer_change_adapter;
    }

    void set_unsaved_changes(PresetsSwitchStates&& unsaved_changes);

    /**
     * @name Implementation of Biz::Preset::IPresetVisualGetter public interface
     * @{
     */
    Domain::Vec2ds system_preset_bed_shape(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    ) const override;

    Domain::Vec2ds system_preset_bed_shape(
        Domain::SelectionId project_id,
        const Domain::Preset::SelectedPreset& selected_preset
    ) const;
    /**@}*/

    bool use_hw_config_short_name() const
    {
        return m_use_hw_config_short_name;
    }

    void set_use_hw_config_short_name(bool use_short_name)
    {
        m_use_hw_config_short_name = use_short_name;
    }

    struct ToolItems {
        std::vector<Domain::Preset::HwToolConfigDef> tool_defs;
        std::vector<std::size_t> selected_tools;
    };

    [[nodiscard]] ToolItems
    get_tool_items(const Domain::Preset::HwPrinterConfig& hw_config);

    struct SheetItems {
        std::vector<Domain::Preset::HwSheetConfigDef> sheet_defs;
        std::size_t selected_sheet{};
    };

    [[nodiscard]] SheetItems
    get_sheet_items(const Domain::Preset::HwPrinterConfig& hw_config);

    /**
     * @param select_same_root_printer_preset  If true, the printer preset with the root id
     *        of the selected one is selected from @p hw_configs. Set to false, when the caller
     *        selects the printer preset itself (the unsaved changes are applied only once).
     */
    bool update_changed_printer_configs(
        const std::vector<Domain::Preset::HwPrinterConfig>& hw_configs,
        bool select_same_root_printer_preset = true
    );

    tl::expected<bool, std::string> migrate_hw_config(
        Domain::Preset::HwPrinterConfig& hw_config
    );


private:
    using ProjectContexts = std::unordered_map<Domain::SelectionId, PresetInteractorProjectContext>;

    enum class ListenerType
    {
        IPresetChangedListener,
        ISlicingInputChangedListener
    };

    //using ListenerInvokeLaterBag = DeduplicatingInvokeLaterBag<ListenerType, PresetItemType, int>;
    using ListenerInvokeLaterBag = InvokeLaterBag;

    PresetInteractorConfigContainerContext& mutable_selected_config_container_context();

    Domain::Preset::SelectedPreset& mutable_selected_printer_preset();

    ProjectContexts::const_iterator get_project_context(Domain::SelectionId project_id) const
    {
        return m_project_contexts.find(project_id);
    }

    ProjectContexts::iterator get_project_context(Domain::SelectionId project_id)
    {
        return m_project_contexts.find(project_id);
    }

    const PresetInteractorProjectContext& get_or_fail_project_context(
        Domain::SelectionId project_id
    ) const
    {
        auto it = m_project_contexts.find(project_id);
        ASSERT(it != m_project_contexts.end());
        return it->second;
    }

    PresetInteractorProjectContext& get_or_fail_project_context(Domain::SelectionId project_id)
    {
        auto it = m_project_contexts.find(project_id);
        ASSERT(it != m_project_contexts.end());
        return it->second;
    }

    PresetInteractorProjectContext& get_or_create_project_context(Domain::SelectionId project_id);
    PresetInteractorConfigContainerContext& get_or_create_config_container_context(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    );
    tl::expected<bool, std::string> migrate_hw_config(
        const Domain::Preset::Bundle& preset_bundle,
        Domain::Preset::HwPrinterConfig& hw_config,
        bool missing_bundle_is_error = true
    );
    std::vector<Domain::Preset::EvaluatedPrinterPreset>
    evaluate_presets_for_hw_config(const Domain::Preset::HwPrinterConfig& hw_config) const;
    PrintCoverageProjectView get_print_coverage_view(
        Domain::SelectionId project_id,
        const Domain::Preset::SelectedPreset& selected
    ) const;
    void disable_uncombinable_extruders(
        Domain::SelectionId project_id,
        Domain::ConfigContainer& cc,
        const std::string& preferred_print_id,
        ListenerInvokeLaterBag& bag
    );
    /**
     * @brief Makes the printer configuration of the last selection a configuration of the
     * preset bundle: an equal one of the bundle replaces it, otherwise it is added to the bundle.
     * The last selection is dropped when its configuration is not usable with the bundle.
     */
    void restore_last_selection_hw_config();
    /**
     * @brief Makes @p selected_preset the last selection, as a whole, and stores it when the
     * last selection is persistent.
     */
    void set_last_selection(const Domain::Preset::SelectedPreset& selected_preset);
    /**
     * @brief Common implementation of the public get_preset_ids_after_selection() overloads:
     * presets of @p hw_config are taken from @p evaluated_presets and @p runtime.
     */
    SelectedPresetIds get_preset_ids_after_selection(
        const Domain::Preset::EvaluatedPrinterPresets& evaluated_presets,
        const RuntimePresets& runtime,
        const Domain::Preset::HwPrinterConfig& hw_config,
        const std::string& printer_preset_id,
        const std::string& print_id,
        const PreferredMaterialTypes& material_types
    ) const;
    /**
     * @brief Updates presets for changed hw configuration
     * @return Returns true if the updated presets are valid, otherwise false---the caller is then
     * responsible to revert changes to changed hw_config of selected config container.
     */
    bool update_changed_selected_preset_hw_config(Domain::Preset::HwPrinterConfig& hw_config);

    /**
     * @brief Returns hw configuration which changes of selected config container start from:
     * the pending invalid one (if it belongs to the selected printer), otherwise the selected one.
     */
    Domain::Preset::HwPrinterConfig hw_config_to_change(Domain::SelectionId project_id) const;

    const std::string& selected_hw_config_id() const;

    /**
     * @brief Original and modified configuration and names of presets with unsaved changes,
     * which get refilled, e.g. after saving a preset. Taken before the refill, as it reverts
     * the modifications (and saving reloads the original presets).
     */
    struct UnsavedChangesBeforeRefill
    {
        Domain::ConfigPack config_original;
        Domain::ConfigPack config_selected;
        PresetSelectionNames preset_names;
    };
    /**
     * @brief Returns unsaved changes of presets, which get refilled after saving the preset of
     * @p kind (and would lose their modifications), or nullopt if there are none.
     * Has to be called before saving.
     * @param saved_slots  Slots of the saved tool print presets (for print and tool print kinds)
     *                     or of the saved material preset (for material kind).
     */
    std::optional<UnsavedChangesBeforeRefill> unsaved_changes_reverted_by_save(
        Domain::Preset::PresetKind kind,
        const std::set<size_t>& saved_slots
    ) const;
    std::optional<UnsavedChangesBeforeRefill> unsaved_changes_reverted_by_print_switch() const;
    std::optional<UnsavedChangesBeforeRefill>
    unsaved_changes_ignoring_disabled_tools(const SelectedPresetPtrs& refilled) const;
    /**
     * @brief Shows unsaved changes dialog for @p unsaved_changes and transfers the modifications
     * the user keeps into the refilled presets.
     * Has to be called after the presets are refilled and their original config boxes refreshed.
     */
    void resolve_unsaved_changes_after_refill(
        const UnsavedChangesBeforeRefill& unsaved_changes,
        const std::string& dialog_title,
        ListenerInvokeLaterBag& bag
    );

    /**
     * @param unsaved_changes  Unsaved changes of presets refilled after the save, see
     *                         unsaved_changes_reverted_by_save().
     */
    void save_user_preset_internal(
        Domain::Preset::PresetKind kind,
        size_t slot_index,
        const KeySet& item_names_to_omit,
        std::string new_name,
        InvokeLaterBag& bag,
        std::optional<UnsavedChangesBeforeRefill> unsaved_changes = std::nullopt
    );
    void update_vendor_presets(std::mutex& mut, Domain::Preset::Bundle& preset_bundle, const std::string& vendor_id);
    void reload_vendor_presets(const std::string& vendor_id);
    /**
     * @brief Points all config box interactors of @p selected_preset to the current original
     * presets.
     * @note reload_vendor_presets() re-creates the evaluated presets, so the original config
     * boxes cached in the interactors are dangling afterwards.
     */
    void refresh_original_config_boxes(Domain::Preset::SelectedPreset& selected_preset);

    /**
     * @param preferred  Print, tool and material presets to select instead of the default ones,
     * each one when it is available for the printer preset. Not used with @p printer_only.
     */
    void fill_config_container_with_selected_preset(
        Domain::ConfigContainer& cc,
        const std::string& printer_hw_config_id,
        const std::string& printer_preset_id,
        bool printer_only,
        ListenerInvokeLaterBag& bag,
        const IO::PresetSelectionState* preferred = nullptr
    );

    void select_printer_config_internal(
        const std::string& printer_hw_config_id,
        bool no_data_update,
        ListenerInvokeLaterBag& bag,
        const PreferredMaterialTypes& material_types = {}
    );
    void select_printer_preset_internal(
        const std::string& printer_hw_config_id,
        const std::string printer_preset_id,
        bool no_data_update,
        ListenerInvokeLaterBag& bag,
        const PreferredMaterialTypes& material_types = {},
        bool cache_outgoing_selection = true
    );
    void select_print_preset_internal(
        const std::string id,
        bool no_data_update,
        ListenerInvokeLaterBag& bag
    );
    void select_tool_print_preset_internal(
        size_t tool_index,
        const std::string id,
        bool no_data_update,
        ListenerInvokeLaterBag& bag
    );
    void select_material_preset_internal(
        size_t material_index,
        const std::string id,
        bool no_data_update,
        const std::optional<std::string>& matdb_uuid,
        ListenerInvokeLaterBag& bag
    );

    bool print_has_unsaved_changes() const;
    bool tool_print_has_unsaved_changes(size_t tool_index) const;
    bool material_has_unsaved_changes(size_t tool_index) const;

    /**
     * @brief Fills the printer config items. The printer config is selected again only if
     * the selected hw config or its printer preset doesn't exist anymore.
     * @return true if the selection was changed and propagated.
     */
    bool fill_printer_configs(bool no_data_update, ListenerInvokeLaterBag& bag);
    void fill_printer_presets(
        bool no_data_update,
        ListenerInvokeLaterBag& bag,
        bool cache_outgoing_selection = true
    );
    void fill_print_presets(
        const Domain::Preset::SelectedPreset& selected_preset,
        bool no_data_update,
        ListenerInvokeLaterBag& bag
    );
    void fill_tools_presets(
        const Domain::Preset::SelectedPreset& selected_preset,
        bool no_data_update,
        ListenerInvokeLaterBag& bag
    );
    void fill_materials_presets(
        Domain::Preset::SelectedPreset& selected_preset,
        bool no_data_update,
        ListenerInvokeLaterBag& bag,
        const PreferredMaterialTypes& material_types = {}
    );
    void cache_selected_materials(
        const Domain::Preset::SelectedPreset& selected_preset,
        bool persist = false
    );
    void restore_cached_materials(
        Domain::Preset::SelectedPreset& selected_preset,
        ListenerInvokeLaterBag& bag
    );
    /** @brief Drops the MatDB links of the slots whose selected material they don't match. */
    void drop_unmatched_matdb_links(Domain::Preset::SelectedPreset& selected_preset);
    void fill_tool_items(const Domain::Preset::HwPrinterConfig& hw_config);

    void fill_sheet_items(const Domain::Preset::HwPrinterConfig& hw_config);

    void fill_selected_material_cbis(
        Domain::Preset::SelectedPreset& selected_preset,
        bool force_fill_originals=false
    );
    void update_print_tool_cbi(
        Domain::Preset::SelectedPreset& selected_preset,
        Domain::SelectionId config_container_id
    );

    /** @brief Returns count of config containers (in all projects) using hw config @p hw_config_id. */
    size_t hw_config_use_count(const std::string& hw_config_id) const;
    bool duplicate_hw_config_if_needed_and_update(Domain::Preset::HwPrinterConfig& hw_config, ListenerInvokeLaterBag& bag);
    /**
     * @brief Same as update_changed_printer_configs(), but listeners and other deferred work
     * run with @p bag, i.e. at the end of the caller's operation.
     * @note If the selected hw config is changed in place and @p select_same_root_printer_preset
     * is false, the caller has to select the printer config itself to apply the changes.
     */
    bool update_changed_printer_configs_internal(
        const std::vector<Domain::Preset::HwPrinterConfig>& hw_configs,
        bool select_same_root_printer_preset,
        ListenerInvokeLaterBag& bag
    );

    void invoke_slicing_input_changed();
    void invoke_on_preset_value_changed(const Domain::ConfigItem& config_item);
    PresetsSwitchStates::iterator find_unsaved_change(
        PresetDiffOperation operation,
        Domain::Preset::PresetKind kind,
        std::optional<size_t> tool_id = std::nullopt);
    void
    process_all_save_changes(Domain::Preset::SelectedPreset& selected_preset, InvokeLaterBag& bag);
    void process_operation_from_unsaved_changes(
        Domain::Preset::SelectedPreset& selected_preset,
        PresetDiffOperation operation,
        ListenerInvokeLaterBag& bag,
        std::optional<Domain::Preset::PresetKind> kind = std::nullopt,
        std::optional<size_t> tool_id = std::nullopt
    );

    /**
     * @brief Removes the preset from the evaluated presets of the bundle. The config containers
     * of all the projects which still use it keep it as a project (runtime) preset.
     */
    void delete_preset(Domain::Preset::PresetKind kind, const std::string& preset_ids);

    /**
     * @brief Returns true if the preset is used by a config container of any project,
     * except @p skipped_preset.
     */
    bool is_preset_used(
        Domain::Preset::PresetKind kind,
        const std::string& preset_id,
        const Domain::Preset::SelectedPreset* skipped_preset
    ) const;

    /**
     * @brief Detaches the preset by detach_to_runtime_presets() in the config containers of all
     * the projects which use it, except @p skipped_preset.
     * @return True if any config container was changed.
     */
    bool detach_preset_usages(
        Domain::Preset::PresetKind kind,
        const std::string& preset_id,
        const Domain::Preset::SelectedPreset* skipped_preset = nullptr
    );

    /**
     * @brief Copies the preset used by the selected preset to the project (runtime) presets and
     * marks it as a runtime one in the selected preset. Detaching a printer (print) preset also
     * detaches the presets selected below it, they are evaluated under it in the bundle.
     */
    void detach_to_runtime_presets(
        Domain::SelectionId project_id,
        Domain::Preset::SelectedPreset& selected_preset,
        Domain::Preset::PresetKind kind,
        const std::string& preset_id
    );

    void set_from_original_value(const Domain::ConfigItem& item, size_t index = 0);

    bool change_hw_config_and_validate(Domain::SelectionId project_id, const std::function<void(Domain::Preset::HwPrinterConfig&)>& modifier);

private:
    using SetAccessorMap = std::map<const OverridableConfigBoxInteractor*, OverridableConfigBoxInteractor::SetAccessor>;

    Domain::Workbench& m_workbench;
    Scene::SceneInteractor& m_scene_interactor;
    Slicing::SlicingInteractor& m_slicing_interactor;
    BackupStore& m_backup_store;
    IO::BundlePaths m_bundle_paths;

    PresetItemObservableList m_printer_configs;
    PresetItemObservableList m_printer_presets;
    PresetItemObservableList m_print_presets;
    PresetItemCompoundObservableList::WriteAccessor m_tool_print_presets_writer;
    PresetItemCompoundObservableList m_tool_print_presets{m_tool_print_presets_writer};
    PresetItemCompoundObservableList::WriteAccessor m_material_presets_writer;
    PresetItemCompoundObservableList m_material_presets{m_material_presets_writer};
    ToolConfigItemCompoundObservableList::WriteAccessor m_tool_items_writer;
    ToolConfigItemCompoundObservableList m_tool_items{m_tool_items_writer};
    SheetConfigItemObservableList m_sheet_items;

    ObjectSettingsInteractor::SetAccessor m_object_settings_interactor_accessor;
    ObjectSettingsInteractor m_object_settings_interactor;

    ProjectContexts m_project_contexts;
    std::optional<IO::PresetSelectionState> m_last_selection;
    using MaterialSelectionCacheKey =
        std::tuple<Domain::SelectionId, Domain::SelectionId, std::string, std::string>;
    std::map<MaterialSelectionCacheKey, std::vector<std::string>> m_material_selection_cache;
    MaterialSelectionLoadCallback m_material_selection_load_callback;
    MaterialSelectionSaveCallback m_material_selection_save_callback;

    ConfigBoxInteractor::SetAccessor m_printer_cbi_accessor;
    ConfigBoxInteractor m_printer_cbi;
    PrintToolConfigBoxInteractor::SetAccessor m_print_tool_cbi_accessor;
    PrintToolConfigBoxInteractor m_print_tool_cbi;
    OverridableCBIObservableList m_material_cbi_list;
    SetAccessorMap m_material_accessors; ///< Contains All SetAccessors currently in use

    Domain::SelectionId m_selected_project_id{Domain::INVALID_ID};

    IPresetDialogManager* m_dialog_manager{ nullptr };
    IMatDbLinkChecker* m_matdb_link_checker{ nullptr };
    IPrinterChangeAdapter* m_printer_change_adapter{nullptr};
    PresetsSwitchStates m_unsaved_changes;
    SelectedPresetIds m_unsaved_changes_selected_ids;

    bool m_use_hw_config_short_name{true};
};
} // namespace Slic3r::Biz::Preset
