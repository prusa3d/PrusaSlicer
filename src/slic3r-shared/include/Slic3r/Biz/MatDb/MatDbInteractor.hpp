#pragma once
#include "Slic3r/Biz/IMdb.hpp"
#include "Slic3r/Biz/ISelectedConfigContainerChangedListener.hpp"
#include "Slic3r/Domain/SelectionId.hpp"
#include "Slic3r/Biz/ObservableList.hpp"

#include "Slic3r/Biz/ConnectPrinter/ConnectFavoriteMaterialService.hpp"
#include "Slic3r/Biz/MatDb/MatDbClient.hpp"
#include "Slic3r/Biz/Preset/IPresetChangedListener.hpp"
#include "Slic3r/Biz/Preset/IMatDbLinkChecker.hpp"
#include "Slic3r/Domain/Workbench.hpp"
#include "Slic3r/Domain/Preset/SelectedPreset.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
}
namespace Slic3r::Biz::Preset {
class PresetInteractor;
}
namespace Slic3r::Biz::MatDb {

struct PresetMatch
{
    std::string preset_id;
    std::string preset_name;
    size_t rank{0};
    bool is_generic{false};
};

using PresetMatches = std::vector<PresetMatch>;

struct MatDbItem
{
    Domain::MatDb::Material material;
    PresetMatches preset_matches;
    bool is_favorite{false};
    bool is_selected{false};
    /// The material is the one the query named as loaded in the printer.
    bool is_loaded{false};
};

struct MatDbInteractorProjectContexts;

class MatDbInteractor final :
    public Preset::IPresetChangedListener,
    public Preset::IMatDbLinkChecker,
    public ConnectPrinter::IConnectFavoriteMaterialsListener,
    public IMdb
{
public:
    MatDbInteractor(Domain::Workbench& workbench, ProjectInteractor& project_interactor);
    ~MatDbInteractor() final;

    /**
     * @brief Opens matdb/matdb.zip from the data directory or, if missing, the resources one.
     * Returns false if neither can be opened.
     */
    bool init_client();
    /** @brief Opens the MatDB archive at @p matdb_path. Returns false if it can't be opened. */
    bool init_client(const std::string& matdb_path);

    const std::set<std::string>& types() const;
    /// @param loaded_uuid Material loaded in the printer, listed at the top and marked as loaded.
    void query(
        size_t material_index,
        const std::string& q,
        const std::optional<std::string>& type,
        bool only_favorites,
        const std::optional<std::string>& loaded_uuid = std::nullopt
    );

    /**
     * @brief Selects @p preset_id for the material slot and applies the MatDB material to it.
     * @return False if the user canceled the switch in the unsaved changes dialog.
     */
    bool select_material_preset(
        size_t material_index,
        const Domain::MatDb::Material& mat,
        const std::string& preset_id
    );


    ObservableList<MatDbItem>& result()
    {
        return m_result;
    }

    const ObservableList<MatDbItem>& result() const
    {
        return m_result;
    }

    std::optional<std::string> get_color(const std::string& uuid) const override;

    std::optional<Domain::MatDb::Material> get_material_by_uuid(const std::string& uuid) const;

    /**
     * @brief Selects the best matching material preset for the MatDB material of @p uuid and
     * remembers the material (spool) for the slot.
     * Presets are matched by the MatDB rules. If the rules only find generic presets (or none),
     * the "{brand} {type}" preset is used, and created from a similar preset when missing.
     * @param type - the material type (e.g. PLA) used to pick or create the brand preset.
     * @param notices - receives a message for each preset that was created.
     * @return False if the material is unknown, no preset matches it or the user canceled.
     */
    bool select_material_by_uuid(
        size_t material_index,
        const std::string& uuid,
        const std::string& type,
        std::vector<std::string>* notices = nullptr
    );

    void
    run_query_if_active(Domain::SelectionId project_id, Domain::SelectionId config_container_id);

    void on_preset_selection_changed(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        Preset::PresetItemType type
    ) override;
    void on_config_container_selection_changed(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    ) override;
    void on_preset_bundles_reloaded() override;

    /**
     * @brief Returns the material slots of @p selected_preset whose preset isn't matched by
     * the linked MatDB material. Links to materials unknown to MatDB are kept.
     */
    std::vector<size_t> unmatched_matdb_link_slots(
        Domain::SelectionId project_id,
        const Domain::Preset::SelectedPreset& selected_preset
    ) const override;

    void on_connect_favorite_materials_changed() override;

private:
    const Domain::Preset::SelectedPreset& selected_preset() const;
    void run_query(Domain::SelectionId project_id);
    bool is_favorite(const Domain::MatDb::Material& mat) const;
    /**
     * @brief Returns presets of slot @p material_index of @p selected_preset matching @p mat,
     * best rank first.
     */
    PresetMatches resolve_preset_matches(
        Domain::SelectionId project_id,
        const Domain::Preset::SelectedPreset& selected_preset,
        size_t material_index,
        const Domain::MatDb::Material& mat
    ) const;

private:

    Domain::Workbench& m_workbench;
    ProjectInteractor& m_project_interactor;
    Preset::PresetInteractor& m_preset_interactor;
    std::unique_ptr<MatDbInteractorProjectContexts> m_projects;
    mutable MatDbClient m_client;
    ObservableList<MatDbItem> m_result;
};

}
