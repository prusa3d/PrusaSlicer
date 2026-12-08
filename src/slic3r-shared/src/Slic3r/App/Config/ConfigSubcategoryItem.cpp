#include "Slic3r/App/Config/ConfigSubcategoryItem.hpp"

#include "Slic3r/Biz/ConfigBoxInteractor.hpp"
#include "Slic3r/Biz/I18N.hpp"

#include "Slic3r/App/Yoga/Text.hpp"
#include "Slic3r/App/Imgui/ImguiExtension.hpp"
#include "Slic3r/App/AppServices.hpp"
#include "Slic3r/App/Mcp/McpServerFooter.hpp"

using namespace Slic3r::App::Yoga;

namespace Slic3r::App {

namespace {

/**
 * @brief Adds the footer of the option group to the container.
 *
 * @return Null when the option group has no footer.
 */
Yoga::Item* config_subcategory_footer_factory(
    Yoga::Item* container,
    Domain::ConfigItemDef::OptionGroup option_group
)
{
    Yoga::Item* footer = nullptr;

    switch (option_group) {
    case Domain::ConfigItemDef::OptionGroup::AppConfig_Services_McpServer:
        footer = container->emplace_back<Mcp::McpServerFooter>(
            AppServices::instance().mcp_server_status_model()
        );
        break;
    default:
        break;
    }

    return footer;
}

} // namespace

ConfigSubcategoryItem::ConfigSubcategoryItem(
    size_t index,
    const Biz::ConfigItemContext& data,
    Biz::IConfigBoxSetter& cbi_container,
    Biz::ConfigBoxInteractor& cbi,
    size_t cbi_index
) :
    Biz::DataObserver<Biz::ConfigItemContext>(index, data),
    m_cbi(cbi),
    m_cbi_container(cbi_container),
    m_cbi_index(cbi_index),
    m_rows_filter_list(std::make_shared<Biz::ObservableListSortFilter<Biz::ConfigItemContext>>())
{
    set_object_name("ConfigSubcategoryItem");
    set_orientation(Orientation::Vertical);
    set_flex_shrink(0);
    set_flags(ImDrawFlags_None);
    set_rounding(0);
    set_gap(0);
    set_padding(Paddings(20.f, 20.f, 20.f, 20.f));

    m_label = emplace_back<Text>(
        Biz::_u8(
            Domain::ConfigItemDef::translate_option_group(m_state->config_item->def().option_group)
        ),
        Render::ImguiFontType::Bold
    );

    m_rows_filter_list->set_filter_fn(
        [this](const Biz::ConfigItemContext& item, size_t) -> bool
        {
            return item.config_item->def().option_group == m_option_group
                && item.config_item->def().category == m_category;
        }
    );
    // also group by row_group
    m_rows_filter_list->set_group_by_fn(
        [](const Biz::ConfigItemContext& item, std::unordered_set<std::string>& seen_keys) -> bool
        {
            const std::string& row_group = item.config_item->def().row_group;
            if (row_group.empty()) {
                return false;
            } else {
                if (seen_keys.contains(row_group)) {
                    return true;
                } else {
                    seen_keys.insert(row_group);
                    return false;
                }
            }
        }
    );
    m_rows_filter_list->set_sort_fn(
        [](const Biz::ConfigItemContext& lhs, const Biz::ConfigItemContext& rhs)
        { return lhs.config_item->def().order < rhs.config_item->def().order; }
    );

    m_rows_filter_list->set_source_model(m_cbi.config_box_list());

    m_rows_list_view = emplace_back<ConfigRowListView>(
        ConfigRowListViewFactory{m_cbi_container, m_cbi, m_cbi_index}
    );
    m_rows_list_view->set_source_list(m_rows_filter_list.get());
    m_rows_list_view->set_orientation(Orientation::Vertical);
    m_rows_list_view->set_gap(5);
    m_rows_list_view->set_padding(Paddings(20.f, 20.f, 20.f, 0.f));

    on_index_update();
    on_data_update();
}

void ConfigSubcategoryItem::navigate_to_item(const Domain::ConfigItem* config_item)
{
    const std::string& name = config_item->name();
    for (size_t row_index = 0; row_index < m_rows_filter_list->size(); ++row_index) {
        if (m_rows_filter_list->at(row_index).config_item->name() == name) {
            m_rows_list_view->item_at(row_index)->navigate_to_item(config_item);
            break;
        }
    }
}

void ConfigSubcategoryItem::clear_navigation()
{
    // Not object_count(): rows removed by a list reset stay children until the next frame.
    for (size_t row_index = 0; row_index < m_rows_list_view->list_item_count(); ++row_index) {
        m_rows_list_view->item_at(row_index)->clear_navigation();
    }
}

void ConfigSubcategoryItem::on_data_update()
{
    m_label->set_text(
        Biz::_u8(
            Domain::ConfigItemDef::translate_option_group(m_state->config_item->def().option_group)
        )
    );

    const Domain::ConfigItemDef::OptionGroup option_group =
        m_state->config_item->def().option_group;
    const Domain::ConfigItemDef::Category category = m_state->config_item->def().category;

    if (option_group != m_option_group || m_category != category) {
        m_option_group = option_group;
        m_category     = category;
        m_rows_filter_list->invalidate();
        replace_footer();
    }
}

void ConfigSubcategoryItem::on_index_update()
{
    ImColor color = m_theme->color_imgui(Platform::Color::WindowBg);
    set_fill(m_index % 2 == 0 ? color : Imgui::adjust_brightness(color, 0.9f));
}

void ConfigSubcategoryItem::replace_footer()
{
    if (m_footer) {
        // Data updates can come while the tree is rendered.
        remove_later(m_footer);
    }

    m_footer = config_subcategory_footer_factory(this, m_option_group);
    if (m_footer) {
        // Lines up with the rows above and keeps the gap between rows.
        m_footer->set_padding(Paddings(20.f, 5.f, 20.f, 0.f));
    }
}

} // namespace Slic3r::App
