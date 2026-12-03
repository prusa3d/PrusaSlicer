#include "Slic3r/App/PreferencesDialog.hpp"
#include "Slic3r/App/AppConfigInteractor.hpp"
#include "Slic3r/App/AppServices.hpp"
#include "Slic3r/App/Config/CategoryUtils.hpp"
#include "Slic3r/App/Mouse3D/Mouse3DController.hpp"
#include "Slic3r/App/Yoga/LayoutButton.hpp"
#include "Slic3r/App/Yoga/StackLayout.hpp"

#include "Slic3r/Biz/I18N.hpp"
#include "Slic3r/Assert.hpp"

#include "Slic3r/App/Navigator.hpp"

#include <fmt/format.h>

namespace Slic3r::App {

PreferencesDialog::PreferencesDialog(
    AppConfigInteractor& app_config_interactor,
    Navigator& navigator
) :
    ConfigSettingsDialog(app_config_interactor, navigator, "PreferencesDialog"),
    m_app_config_interactor(app_config_interactor),
    m_app_config_changed_listener_scope(app_config_interactor, *this),
    m_dirty_categorizer(std::make_shared<DirtyCategorizer>())
{
    content_item()->set_modal(true);

    // The revert button is the only footer item, the footer keeps its height when it is hidden.
    m_footer->set_min_height(50.f);

    m_revert_button = add_footer_button(Biz::_u8L("Revert"), Render::Icon::UndoGizmo);
    m_revert_button->set_icon_tint(m_theme->color_imgui(Platform::Color::AccentTertiary));
    m_revert_button->set_label_color(m_theme->color_imgui(Platform::Color::AccentTertiary));
    m_revert_button->callbacks().action = [this]
    {
        m_app_config_interactor.discard_all_changes([this](const Domain::ConfigItem& item)
                                                    { return is_item_shown(item.def()); });
    };

    Tab* tab = append_tab(Biz::_u8L("Preferences"));
    m_config_tabs.emplace_back(
        std::make_unique<ConfigTab>(
            &app_config_interactor.app_config_cbi(),
            tab,
            app_config_interactor
        )
    );
    m_config_tabs.front()->observable_categorizer->set_filter_fn(
        [this](const Biz::ConfigItemContext& data) { return is_item_shown(data.config_item->def()); }
    );

    m_dirty_categorizer->set_filter_fn([](const Biz::ConfigItemContext& data)
                                       { return data.is_dirty(); });
    m_dirty_categorizer->set_group_by_fn(
        [](const Biz::ConfigItemContext& data,
           std::unordered_set<Domain::ConfigItemDef::Category>& seen_keys) -> bool
        { return !seen_keys.insert(data.config_item->def().category).second; }
    );
    m_dirty_categorizer->set_category_getter_fn(
        [](const Biz::ConfigItemContext& data) -> Domain::ConfigItemDef::Category
        { return data.config_item->def().category; }
    );
    m_dirty_categorizer->set_source_model(app_config_interactor.app_config_cbi().config_box_list()
    );

    m_config_tabs.front()->category_page_transformer->set_transform_fn(
        [this](const Biz::ConfigItemContext& data, size_t index)
        {
            const Domain::ConfigItemDef::Category category = data.config_item->def().category;
            const Domain::PrinterTechnology pt             = Domain::PrinterTechnology::FFF;
            return PageEntry{
                Biz::_u8(Domain::ConfigItemDef::translate_category(category, pt)),
                CategoryUtils::category_render_icon(category, pt),
                m_dirty_categorizer->contains(category)
            };
        }
    );

    on_reset();
}

void PreferencesDialog::on_app_config_changed(const std::string& key)
{
    // A closed dialog is updated by on_about_to_show().
    if (!opened()) {
        return;
    }

    const Domain::ConfigItemDef& changed_item_def = m_app_config_interactor.item_def(key);
    if (is_item_shown(changed_item_def)) {
        update_ui_state(&changed_item_def);
    }
}

bool PreferencesDialog::is_item_shown(const Domain::ConfigItemDef& item_def) const
{
    if (item_def.category == Domain::ConfigItemDef::Category::Hidden) {
        return false;
    } else if (item_def.category == Domain::ConfigItemDef::Category::AppConfig_Mouse3D) {
        return m_mouse_3d_page_visible;
    }

    return true;
}

void PreferencesDialog::update_ui_state(const Domain::ConfigItemDef* changed_item_def)
{
    m_revert_button->set_visible(m_app_config_interactor.has_changes(
        [this](const Domain::ConfigItem& item) { return is_item_shown(item.def()); }
    ));

    ASSERT(!m_config_tabs.empty());
    const ConfigTabPtr& config_tab        = m_config_tabs.front();
    const auto& category_page_transformer = config_tab->category_page_transformer;
    if (changed_item_def) {
        // The pages follow the items of the categorizer, one item per category.
        const auto& categorizer = config_tab->observable_categorizer;
        for (size_t index = 0; index < categorizer->size(); ++index) {
            if (categorizer->at(index).config_item->def().category == changed_item_def->category) {
                category_page_transformer->on_updated(index);
                return;
            }
        }
    } else {
        ASSERT(category_page_transformer->size() > 0);
        category_page_transformer->on_updated({0, category_page_transformer->size() - 1});
    }
}

void PreferencesDialog::on_about_to_show()
{
    const AppServices& app_services = AppServices::instance();
    const bool mouse_3d_connected =
        app_services.has_mouse_3d_controller() && app_services.mouse_3d_controller().is_connected();
    if (mouse_3d_connected != m_mouse_3d_page_visible) {
        m_mouse_3d_page_visible = mouse_3d_connected;

        const ConfigTabPtr& config_tab = m_config_tabs.front();
        const size_t shown_page_index  = config_tab->tab->pages_stack_layout->current_index();
        const bool mouse_3d_page_shown =
            config_tab->observable_categorizer->at(shown_page_index).config_item->def().category
            == Domain::ConfigItemDef::Category::AppConfig_Mouse3D;
        config_tab->observable_categorizer->invalidate();
        if (mouse_3d_page_shown) {
            config_tab->tab->page_list_view->item_at(0)->callbacks().action();
        }
    }

    update_ui_state();
}

void PreferencesDialog::on_reset()
{
    for (size_t tab_index = 1; tab_index < m_tabs.size(); ++tab_index) {
        remove_tab(1);
    }
    m_tabs.erase(m_tabs.cbegin() + 1, m_tabs.cend());
}

void PreferencesDialog::close_action()
{
    m_navigator.set_modal_dialog(ModalDialog::None);
}

} // namespace Slic3r::App
