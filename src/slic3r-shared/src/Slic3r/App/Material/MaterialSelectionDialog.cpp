#include "Slic3r/App/Material/MaterialSelectionDialog.hpp"

#include "Slic3r/App/Yoga/Icon.hpp"
#include "Slic3r/App/Yoga/InputText.hpp"
#include "Slic3r/App/Yoga/Separator.hpp"
#include "Slic3r/App/Yoga/LayoutButton.hpp"
#include "Slic3r/App/Yoga/StackLayout.hpp"
#include "Slic3r/App/Yoga/ComboBox.hpp"
#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/App/AppServices.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/App/Material/MaterialSettingsDialog.hpp"
#include "Slic3r/App/AppConfigInteractor.hpp"
#include "Slic3r/App/PrinterSearchFunction.hpp"

#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/I18N.hpp"

#include <boost/locale.hpp>

using namespace Slic3r::App::Yoga;
using namespace Slic3r::Biz;

namespace Slic3r::App {

constexpr size_t presets_tab_index   = 0;
constexpr size_t materials_tab_index = 1;

static bool is_favorite(const Biz::Preset::PresetItem& preset_item)
{
    return AppServices::instance()
        .app_config_interactor()
        .app_settings_advanced()
        .contains_material_favorite_preset(preset_item.id);
}

MaterialSelectionDialog::ProjectContext& MaterialSelectionDialog::context()
{
    return m_project_contexts->selected();
}

const MaterialSelectionDialog::ProjectContext& MaterialSelectionDialog::context() const
{
    return m_project_contexts->selected();
}

void MaterialSelectionDialog::update_current_context()
{
    if (m_current_context != context()) {
        m_current_context = context();
        if (LayoutButton* checked_type_button =
                dynamic_cast<LayoutButton*>(m_material_type_button_group.checked_button());
            m_current_context.type_filter != checked_type_button->label())
        {
            m_type_filter_buttons
                .at(m_current_context.type_filter.empty() ? Biz::_u8L("All") :
                                                            m_current_context.type_filter)
                ->set_checked(true);
        }
        m_material_filter->invalidate();
    }
}

void MaterialSelectionDialog::update_material_filter()
{
    if (m_material_index == Domain::INVALID_ID) {
        return;
    }
    const std::optional<std::string> material = m_combobox_material_type->current_index() == 0 ?
        std::nullopt :
        std::optional<std::string>{m_combobox_material_type->current_label()};

    const std::string loaded_uuid =
        Biz::PhysicalPrinter::loaded_material(
            m_project_interactor.physical_printer_interactor().selected_physical_printer_data(),
            m_material_index
        )
            .matdb_uuid;

    m_project_interactor.matdb_interactor().query(
        m_material_index,
        m_input_text_search_materials->text(),
        material,
        m_only_favorite_materials_button->checked(),
        loaded_uuid.empty() ? std::nullopt : std::optional{loaded_uuid}
    );
}

MaterialSelectionDialog::
    MaterialSelectionDialog(Biz::ProjectInteractor& project_interactor, Navigator& navigator) :
    Yoga::Dialog({Biz::_u8L("Profiles"), Biz::_u8L("Materials")}, "MaterialSelectionDialog"),
    m_preset_changed_listener_scope(project_interactor.preset_interactor(), *this),
    m_selected_config_container_changed_listener_scope(project_interactor, *this),
    m_physical_printer_changed_listener_scope(
        project_interactor.physical_printer_interactor(),
        *this
    ),
    m_project_interactor(project_interactor),
    m_navigator(navigator),
    m_material_presets(m_project_interactor.preset_interactor().material_presets()),
    m_material_filter(std::make_shared<Biz::ObservableListSortFilter<Biz::Preset::PresetItem>>()),
    m_material_searcher(
        std::make_shared<Biz::ObservableListSearcher<Biz::Preset::PresetItem>>(score_preset_item)
    )
{
    set_resizable(true);
    set_pinnable(true);

    m_material_searcher->set_max_found_items(64);
    m_project_contexts = std::make_unique<Biz::ProjectScoped<ProjectContext>>(project_interactor);

    m_material_settings_dialog =
        content_item()->emplace_back<MaterialSettingsDialog>(project_interactor, m_navigator, this);
    m_material_presets.add_listener<Biz::IListObserver<Biz::Preset::PresetItemObservableList>>(
        this
    );

    set_implicit_size(350_fpx, 430_fpx);
    content_item()->set_min_width(350_fpx);
    content_item()->set_min_height(300_fpx);

    content()->set_orientation(Orientation::Vertical);
    content()->set_flex_grow(1);
    content()->set_gap(5_fpx);

    m_stack_layout = content()->emplace_back<StackLayout>();
    m_stack_layout->set_flex_grow(1);
    m_stack_layout->set_orientation(Orientation::Vertical);

    m_page_presets = m_stack_layout->emplace_back<Item>();
    m_page_presets->set_orientation(Orientation::Vertical);
    m_page_presets->set_flex_grow(1);
    m_page_presets->set_gap(5_fpx);

    create_page_presets();

    m_page_materials = m_stack_layout->emplace_back<Item>();
    m_page_materials->set_orientation(Orientation::Vertical);
    m_page_materials->set_flex_grow(1);
    m_page_materials->set_gap(5_fpx);

    create_page_materials();

    set_material_index(0);

    if (m_materials_tab_enabled) {
        set_current_tab(
            AppServices::instance().app_config_interactor().get<int>("last_material_selection_dialog_tab")
        );
    }
}

MaterialSelectionDialog::~MaterialSelectionDialog()
{
    m_material_presets.remove_listener<Biz::IListObserver<Biz::Preset::PresetItemObservableList>>(
        this
    );
}

MaterialSelectionDialog::Callbacks& MaterialSelectionDialog::material_selection_callbacks()
{
    return m_callbacks;
}

std::optional<std::string> MaterialSelectionDialog::material_type() const
{
    const std::optional<std::string> material = m_combobox_material_type->current_index() == 0 ?
        std::nullopt :
        std::optional<std::string>{m_combobox_material_type->current_label()};
    return material;
}

void MaterialSelectionDialog::set_material_index(size_t material_index)
{
    auto project_id = m_project_contexts->selected_project_id();
    if (m_material_index == material_index) {
        if (m_project_id != project_id) {
            m_project_id = project_id;
            update_material_filter();

        }
        return;
    }

    m_material_index = material_index;
    m_project_id = project_id;

    update_preset_list();

    update_material_filter();
    update_row_status_indicators();
}

void MaterialSelectionDialog::on_list_selection_changed(Domain::SelectionId new_selection)
{
    const Biz::Preset::PresetItem& selected_preset_item = m_preset_list->items().at(new_selection);

    for (size_t index = 0; index < m_selection_row_list_view->list_item_count(); ++index) {
        AbstractButton* button =
            dynamic_cast<AbstractButton*>(m_selection_row_list_view->item_at(index));
        ASSERT(button);
        if (m_material_searcher->at(index).id == selected_preset_item.id) {
            button->set_checked(true);
            m_selection_row_list_view->scroll_at_item(m_selection_row_list_view->item_at(index));
        } else {
            button->set_checked(false);
        }
    }
}

void MaterialSelectionDialog::on_will_be_reset(std::optional<size_t> new_size)
{
    if (m_preset_list) {
        m_preset_list->remove_listener<Biz::IListSelectionChangedListener>(this);
        m_preset_list = nullptr;
    }

    m_material_filter->set_source_model(nullptr);
}

void MaterialSelectionDialog::on_reset()
{
    m_material_index = m_material_presets.size() ?
        std::clamp(m_material_index, std::size_t{0}, m_material_presets.size() - 1) :
        Domain::INVALID_ID;

    update_current_context();
    update_preset_list();
}

void MaterialSelectionDialog::close_action()
{
    m_navigator.set_opened_dialog(nullptr);
}

void MaterialSelectionDialog::on_about_to_show()
{
    m_project_interactor.connect_favorite_material_service().request_refresh();
    update_row_status_indicators();
}

void MaterialSelectionDialog::on_tab_selected(int current_index)
{
    m_stack_layout->set_current_index(current_index);

    if (!m_materials_tab_enabled) {
        return;
    }
    AppServices::instance().app_config_interactor().set(
        "last_material_selection_dialog_tab",
        current_index
    );
}

static bool has_filament_types(const Biz::ProjectInteractor& project_interactor)
{
    // The type filter buttons are filament types, SLA materials have none.
    return project_interactor.preset_interactor().selected_printer_preset().technology()
        == Domain::PrinterTechnology::FFF;
}

void MaterialSelectionDialog::update_materials_tab_enabled()
{
    const bool enabled = has_filament_types(m_project_interactor);
    if (m_materials_tab_enabled == enabled) {
        return;
    }
    m_materials_tab_enabled = enabled;
    set_tab_enabled(materials_tab_index, enabled);

    if (!enabled) {
        if (current_tab_index() == materials_tab_index) {
            set_current_tab(presets_tab_index);
        }
    } else {
        set_current_tab(
            AppServices::instance().app_config_interactor().get<int>("last_material_selection_dialog_tab")
        );
    }
}

void MaterialSelectionDialog::update_preset_list()
{
    m_type_filters->set_visible(has_filament_types(m_project_interactor));
    update_materials_tab_enabled();

    if (m_preset_list) {
        m_preset_list->remove_listener<Biz::IListSelectionChangedListener>(this);
        m_preset_list = nullptr;
    }

    if (m_material_index == Domain::INVALID_ID) {
        return;
    }

    m_preset_list = &m_material_presets.at(m_material_index);
    m_preset_list->add_listener<Biz::IListSelectionChangedListener>(this);

    m_material_filter->set_source_model(&m_preset_list->items());
    on_list_selection_changed(m_preset_list->selected_index());
}

void MaterialSelectionDialog::create_page_presets()
{
    m_type_filters = m_page_presets->emplace_back<Item>();
    m_type_filters->set_orientation(Orientation::Horizontal);
    m_type_filters->set_gap(5_fpx);
    m_type_filters->set_flex_shrink(0);

    for (const std::string& filter_btn_name :
         std::initializer_list<std::string>{_u8L("All"), "PLA", "PETG", "ASA"})
    {
        LayoutButton* btn = m_type_filters->emplace_back<LayoutButton>(filter_btn_name);
        btn->set_checkable(true);
        btn->set_flex_grow(1.f);
        m_type_filter_buttons[filter_btn_name] = btn;
        m_material_type_button_group.insert_button(btn);
    }
    m_material_type_button_group.callbacks().checked_changed =
        [this](AbstractButton* current_checked, AbstractButton*)
    {
        context().type_filter = dynamic_cast<LayoutButton*>(current_checked)->label();
        update_current_context();
        update_preset_list();
    };

    m_material_filter->set_filter_fn(
        [this](const Biz::Preset::PresetItem& data, size_t) -> bool
        {
            const std::string& type_filter =
                m_current_context.type_filter.empty() ? _u8L("All") : m_current_context.type_filter;
            if (type_filter != _u8L("All") && has_filament_types(m_project_interactor)) {
                const auto& selected_preset =
                    m_project_interactor.preset_interactor().selected_printer_preset();
                const auto& config = m_project_interactor.preset_interactor()
                                         .get_material_preset(
                                             selected_preset.hw_config.id,
                                             selected_preset.printer.id,
                                             selected_preset.print.id,
                                             m_material_index,
                                             data.id
                                         )
                                         .first.get()
                                         .config_box();
                if (config.items.opt("filament_type").get<std::string>() != type_filter) {
                    return false;
                }
            }
            if (m_only_favorites_button->checked() && !is_favorite(data)) {
                return false;
            }

            return true;
        }
    );

    m_page_presets->emplace_back<Separator>(Orientation::Horizontal)->set_flex_shrink(0);

    Item* search_row = m_page_presets->emplace_back<Item>();
    search_row->set_flex_shrink(0);
    search_row->set_gap(5_fpx);
    Icon* icon = search_row->emplace_back<Icon>(Render::Icon::Search);
    icon->set_width(16_fpx);
    icon->set_fill_mode(Icon::FillMode::PreservedAspectCentered);
    m_input_text_search_presets = search_row->emplace_back<InputText>();
    m_input_text_search_presets->set_hint(_u8L("Search..."));
    m_input_text_search_presets->set_flex_grow(1);
    m_input_text_search_presets->callbacks().text_changed = [this]()
    { m_material_searcher->set_search_text(m_input_text_search_presets->text()); };

    m_only_favorites_button = search_row->emplace_back<LayoutButton>(
        std::string(),
        Render::Icon::Star,
        Biz::_u8L("Only favorites")
    );
    m_only_favorites_button->set_width(24_fpx);
    m_only_favorites_button->set_height(24_fpx);
    m_only_favorites_button->set_checkable(true);
    m_only_favorites_button->set_self_align(YGAlignCenter);
    m_only_favorites_button->callbacks().checked_changed = [this](bool checked)
    {
        m_only_favorites_button->set_icon(checked ? Render::Icon::StarSolid : Render::Icon::Star);
        m_only_favorites_button->set_tooltip(
            checked ? Biz::_u8L("Show all items") : Biz::_u8L("Filter only favorited items")
        );
        m_material_filter->invalidate();
        AppServices::instance().app_config_interactor().set("materials_only_favorites", checked);
        update_preset_list();
    };
    on_app_config_changed("materials_only_favorites");

    m_page_presets->emplace_back<Separator>(Orientation::Horizontal)->set_flex_shrink(0);

    Item* scroll_area = m_page_presets->emplace_back<Item>();
    scroll_area->set_orientation(Orientation::Vertical);
    scroll_area->set_flex_grow(1);
    scroll_area->set_min_height(0);

    m_selection_row_list_view = scroll_area->emplace_back<
        SelectionRowListView>(SelectionRowListViewFactory{
        [this]() { m_navigator.set_opened_dialog(nullptr); },
        [this](size_t index)
        {
            const Biz::Preset::PresetItem& preset_item =
                *m_selection_row_list_view->item_at(index)->state();
            AppServices::instance()
                .app_config_interactor()
                .app_settings_advanced()
                .toggle_material_favorite_preset(preset_item.id);
            m_material_filter->invalidate();
            if (!is_favorite(preset_item) && m_only_favorites_button->checked()) {
                on_list_selection_changed(m_preset_list->selected_index());
            }
        },
        [this](size_t index)
        {
            return index < m_selection_row_list_view->list_item_count()
                && is_favorite(*m_selection_row_list_view->item_at(index)->state());
        },
        [this]()
        {
            if (!m_material_settings_dialog->opened()) {
                m_navigator.set_opened_dialog(m_material_settings_dialog);
            }
        },
        m_material_index,
        m_project_interactor.preset_interactor(),
        m_project_interactor.physical_printer_interactor()
    });
    m_selection_row_list_view->set_orientation(Orientation::Vertical);
    m_selection_row_list_view->set_gap(5_fpx);
    m_selection_row_list_view->set_margin({0.f, 0.f, -10_fpx, 0.f});
    m_selection_row_list_view->set_padding({0.f, 0.f, 15_fpx, 0.f});
    m_selection_row_list_view->set_source_list(m_material_searcher.get());

    m_material_searcher->set_source_model(m_material_filter.get());

    // Material Settings Dialog setup
    m_material_settings_dialog->attach_to_item(content_item(), Position::Left);

    m_material_settings_dialog->dialog_callbacks().tab_selected = [this](size_t current_index)
    {
        if (m_callbacks.advanced_settings_tab_opened) {
            m_callbacks.advanced_settings_tab_opened(current_index);
        }
    };
}

void MaterialSelectionDialog::create_page_materials()
{
    Item* filters_wrap = m_page_materials->emplace_back<Item>();
    filters_wrap->set_orientation(Orientation::Horizontal);
    filters_wrap->set_gap(5_fpx);
    filters_wrap->set_flex_shrink(0);

    m_combobox_material_type = filters_wrap->emplace_back<ComboBox>("ComboBoxMaterialType");
    m_combobox_material_type->set_width(140_fpx);
    std::vector<std::string> types{Biz::_u8L("Any material")};
    types.reserve(m_project_interactor.matdb_interactor().types().size() + 1);
    std::ranges::copy(m_project_interactor.matdb_interactor().types(), std::back_inserter(types));
    m_combobox_material_type->set_items(types);
    m_combobox_material_type->callbacks().selection_changed = [this](int)
    { update_material_filter(); };

    m_page_materials->emplace_back<Separator>(Orientation::Horizontal)->set_flex_shrink(0);

    Item* search_row = m_page_materials->emplace_back<Item>();
    search_row->set_flex_shrink(0);
    search_row->set_gap(5_fpx);
    Icon* icon = search_row->emplace_back<Icon>(Render::Icon::Search);
    icon->set_width(16_fpx);
    icon->set_fill_mode(Icon::FillMode::PreservedAspectCentered);
    m_input_text_search_materials = search_row->emplace_back<InputText>();
    m_input_text_search_materials->set_hint(_u8L("Search..."));
    m_input_text_search_materials->set_flex_grow(1);
    m_input_text_search_materials->callbacks().text_changed = [this]()
    { update_material_filter(); };

    m_only_favorite_materials_button = search_row->emplace_back<LayoutButton>(
        std::string(),
        Render::Icon::Star,
        Biz::_u8L("Filter only favorited items")
    );
    m_only_favorite_materials_button->set_width(24_fpx);
    m_only_favorite_materials_button->set_height(24_fpx);
    m_only_favorite_materials_button->set_checkable(true);
    m_only_favorite_materials_button->set_self_align(YGAlignCenter);
    m_only_favorite_materials_button->callbacks().checked_changed = [this](bool checked)
    {
        m_only_favorite_materials_button->set_icon(
            checked ? Render::Icon::StarSolid : Render::Icon::Star
        );
        m_only_favorite_materials_button->set_tooltip(
            checked ? Biz::_u8L("Show all items") : Biz::_u8L("Filter only favorited items")
        );
        update_material_filter();
        AppServices::instance().app_config_interactor().set(
            "matdb_materials_only_favorites",
            checked
        );
    };

    on_app_config_changed("matdb_materials_only_favorites");

    m_page_materials->emplace_back<Separator>(Orientation::Horizontal)->set_flex_shrink(0);

    Item* scroll_area = m_page_materials->emplace_back<Item>();
    scroll_area->set_orientation(Orientation::Vertical);
    scroll_area->set_flex_grow(1);
    scroll_area->set_min_height(0);

    m_spool_selection_row_list_view =
        scroll_area->emplace_back<SpoolSelectionRowListView>(SpoolSelectionRowListViewFactory{
            m_project_interactor.matdb_interactor(),
            m_material_index,
            [this](size_t checked_index)
            {
                for (size_t i = 0; i < m_spool_selection_row_list_view->list_item_count(); ++i) {
                    if (i == checked_index) {
                        continue;
                    }
                    m_spool_selection_row_list_view->item_at(i)->set_checked(false);
                }
            },
            [this]
            {
                const size_t count = m_spool_selection_row_list_view->list_item_count();
                for (size_t i = 0; i < count; ++i) {
                    m_spool_selection_row_list_view->item_at(i)->set_checked(false);
                }
                if (count > 0) {
                    m_spool_selection_row_list_view->scroll_at_item(
                        m_spool_selection_row_list_view->item_at(0)
                    );
                }
                close_action();
            }
        });
    m_spool_selection_row_list_view->set_orientation(Orientation::Vertical);
    m_spool_selection_row_list_view->set_gap(5_fpx);
    m_spool_selection_row_list_view->set_margin({0.f, 0.f, -10_fpx, 0.f});
    m_spool_selection_row_list_view->set_padding({0.f, 0.f, 15_fpx, 0.f});
    m_spool_selection_row_list_view->set_source_list(
        &m_project_interactor.matdb_interactor().result()
    );
}

void MaterialSelectionDialog::on_selected_physical_printer_changed()
{
    update_row_status_indicators();
    update_material_filter();
}

void MaterialSelectionDialog::on_selected_physical_printer_updated()
{
    update_row_status_indicators();
    update_material_filter();
}

void MaterialSelectionDialog::update_row_status_indicators()
{
    for (size_t i = 0; i < m_selection_row_list_view->list_item_count(); ++i) {
        m_selection_row_list_view->item_at(i)->update_status_indicator();
    }
}

MaterialSettingsDialog& MaterialSelectionDialog::material_settings_dialog()
{
    return *m_material_settings_dialog;
}

void MaterialSelectionDialog::on_app_config_changed(const std::string& key)
{
    if (key == "materials_only_favorites") {
        m_only_favorites_button->set_checked(
            AppServices::instance().app_config_interactor().get<bool>("materials_only_favorites")
        );
    } else if (key == "matdb_materials_only_favorites") {
        m_only_favorite_materials_button->set_checked(
            AppServices::instance().app_config_interactor().get<bool>("matdb_materials_only_favorites")
        );
    }
}

void MaterialSelectionDialog::on_preset_selection_changed(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id,
    Biz::Preset::PresetItemType type
)
{
    if (type == Biz::Preset::PresetItemType::PrinterPreset
        && project_id == m_project_interactor.selected_project_id()
        && config_container_id == m_project_interactor.selected_config_container_id())
    {
        update_materials_tab_enabled();
    }
}

void MaterialSelectionDialog::on_selected_config_container_changed(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id
)
{
    update_materials_tab_enabled();
}

} // namespace Slic3r::App
