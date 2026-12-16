#pragma once

#include "Slic3r/App/AppConfigInteractor.hpp"
#include "Slic3r/App/ConfigSettingsDialog.hpp"
#include "Slic3r/App/DirtyCategoryList.hpp"
#include "Slic3r/App/IAppConfigChangedListener.hpp"

#include "Slic3r/Biz/Platform/ListenerScope.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
class ConfigBoxInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::Biz::Preset {
class PresetInteractor;
} // namespace Slic3r::Biz::Preset

namespace Slic3r::App::Yoga {
class LayoutButton;
} // namespace Slic3r::App::Yoga

namespace Slic3r::App {

class Navigator;

class PreferencesDialog :
    public ConfigSettingsDialog,
    public Biz::IListObserver<Biz::ConfigBoxInteractor>,
    public IAppConfigChangedListener
{
public:
    explicit PreferencesDialog(AppConfigInteractor& app_config_interactor, Navigator& navigator);

    void on_reset() override;

    void on_app_config_changed(const std::string& key) override;

protected:
    void close_action() override;

private:
    void on_about_to_show() override;

    /** Whether the item has a row in the dialog, only these items are reverted by the dialog. */
    bool is_item_shown(const Domain::ConfigItemDef& item_def) const;

    /**
     * @brief Updates the revert button and the highlight of the pages with changed items, only
     * of the page of @p changed_item_def when it is set.
     */
    void update_ui_state(const Domain::ConfigItemDef* changed_item_def = nullptr);

    using DirtyCategorizer = DirtyCategoryList<Biz::ConfigItemContext>;

    AppConfigInteractor& m_app_config_interactor;
    Biz::ListenerScope<IAppConfigChangedListener, AppConfigInteractor, PreferencesDialog>
        m_app_config_changed_listener_scope;

    // Categories with items that differ from their default values, their pages are highlighted.
    Biz::UnsharedPointer<DirtyCategorizer> m_dirty_categorizer;

    Yoga::LayoutButton* m_revert_button{nullptr};

    // The config tab creates all pages, they can be removed only when the dialog is in the tree.
    bool m_mouse_3d_page_visible{true};
};

} // namespace Slic3r::App
