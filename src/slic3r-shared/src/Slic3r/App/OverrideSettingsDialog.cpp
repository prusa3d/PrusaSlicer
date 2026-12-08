#include "Slic3r/App/OverrideSettingsDialog.hpp"

#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/I18N.hpp"

#include "Slic3r/App/Yoga/StackLayout.hpp"
#include "Slic3r/App/Yoga/Text.hpp"
#include "Slic3r/App/Yoga/Separator.hpp"

using namespace Slic3r::App::Yoga;

namespace Slic3r::App {

OverrideSettingsDialog::OverrideSettingsDialog(Biz::ProjectInteractor& project_interactor) :
    Dialog({Biz::_u8L("Settings")}, "OverrideSettingsDialog"),
    m_project_interactor(project_interactor)
{
    set_resizable(true);
    set_pinnable(true);

    set_implicit_size(350_fpx, 455_fpx);
    content_item()->set_min_width(350_fpx);
    content_item()->set_min_height(455_fpx);
    content()->set_padding(20_fpx);
    content()->set_flex_grow(1);

    Biz::Preset::PresetInteractor& preset_interactor = project_interactor.preset_interactor();

    content()->set_orientation(Orientation::Vertical);
    m_stack_layout = content()->emplace_back<StackLayout>();
    m_stack_layout->set_orientation(Orientation::Vertical);
    m_stack_layout->set_flex_grow(1);

    m_categorizer = std::make_shared<ObservableOverrideCategorizer>();
    m_categorizer->set_ignored_categories({Domain::ConfigItemDef::Category::Object_Extruders});

    m_select_category = [this](Domain::ConfigItemDef::Category category)
    {
        if (m_current_category != category) {
            m_current_category = category;
            m_category_filter->invalidate();
            m_options_category_text->set_text(
                Biz::_u8(
                    Domain::ConfigItemDef::translate_category(
                        category,
                        m_project_interactor.selected_config_container().print_technology()
                    )
                )
            );
        }
        m_stack_layout->set_current_index(1);
    };

    m_override_category_list_view = m_stack_layout->emplace_back<OverrideCategoryListView>(
        OverrideCategoryFactory{project_interactor, m_select_category}
    );
    m_override_category_list_view->set_orientation(Orientation::Vertical);
    m_override_category_list_view->set_gap(5_fpx);
    m_override_category_list_view->set_padding(0);
    m_override_category_list_view->set_source_list(m_categorizer.get());

    m_categorizer->set_source_model(
        preset_interactor.object_settings_interactor().object_observable_list()
    );

    Item* options_page = m_stack_layout->emplace_back<Item>();
    options_page->set_orientation(Orientation::Vertical);
    options_page->set_flex_grow(1);
    options_page->set_gap(5_fpx);

    Item* back_row = options_page->emplace_back<Item>();
    back_row->set_gap(5_fpx);
    back_row->set_flex_shrink(0);
    back_row->set_margin({0, -10, 0, 0});
    LayoutButton* back_button = back_row->emplace_back<LayoutButton>(std::string{}, Render::Icon::ChevronLeft);
    back_button->set_width(22_fpx);
    back_button->set_height(22_fpx);
    back_button->set_content_padding(Paddings(0));
    back_button->set_background_color(Platform::Color::ButtonTransparent);
    back_button->callbacks().action = [this]() { on_about_to_show(); };
    m_options_category_text         = back_row->emplace_back<Text>(std::string());
    m_options_category_text->set_flex_grow(1);
    m_options_category_text->set_self_align(YGAlignCenter);
    m_options_category_text->set_font_type(Render::ImguiFontType::Bold);

    Separator* separator = options_page->emplace_back<Separator>(Orientation::Horizontal);
    separator->set_margin(Margins(-20_fpx, 0));
    separator->set_flex_shrink(0);

    m_category_filter = std::make_shared<OverrideConfigFilter>();
    m_category_filter->set_filter_fn(
        [this](const Biz::OverrideItem& item, size_t) -> bool
        { return item.is_override() && item.config_item->def().category == m_current_category; }
    );
    m_category_filter->set_sort_fn(
        [](const Biz::OverrideItem& lhs, const Biz::OverrideItem& rhs)
        {
            return lhs.config_item->def().option_group < rhs.config_item->def().option_group
                || (lhs.config_item->def().category == rhs.config_item->def().category
                    && lhs.config_item->def().option_group == rhs.config_item->def().option_group
                    && lhs.config_item->def().order < rhs.config_item->def().order);
        }
    );
    // also group by option_group
    m_category_filter->set_group_by_fn(
        [](const Biz::OverrideItem& item,
           std::unordered_set<Domain::ConfigItemDef::OptionGroup>& seen_keys) -> bool
        {
            const Domain::ConfigItemDef::OptionGroup& option_group =
                item.config_item->def().option_group;
            if (option_group == Domain::ConfigItemDef::OptionGroup::Unknown) {
                PANIC("All option groups have to be known");
            } else {
                if (seen_keys.contains(option_group)) {
                    return true;
                } else {
                    seen_keys.insert(option_group);
                    return false;
                }
            }
        }
    );

    m_override_config_list_view = options_page->emplace_back<OverrideConfigListView>(
        OverrideConfigListViewFactory{preset_interactor}
    );
    m_override_config_list_view->set_orientation(Orientation::Vertical);
    m_override_config_list_view->set_gap(10_fpx);
    m_override_config_list_view->set_margin(Margins(0, 0, -20_fpx, 0));
    m_override_config_list_view->set_padding(Paddings(0, 0, 10_fpx, 0));
    m_override_config_list_view->set_source_list(m_category_filter.get());
    m_override_config_list_view->set_flex_grow(1);
    m_override_config_list_view->set_min_height(0);

    m_category_filter->set_source_model(
        preset_interactor.object_settings_interactor().object_observable_list()
    );
}

void OverrideSettingsDialog::open_for_category(Domain::ConfigItemDef::Category category)
{
    if (!opened()) {
        open();
    }
    if (m_select_category) {
        m_select_category(category);
    }
}

void OverrideSettingsDialog::on_about_to_show()
{
    m_stack_layout->set_current_index(0);
}

} // namespace Slic3r::App
