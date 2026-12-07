#include "Slic3r/App/ObjectList/InstanceItem.hpp"

#include "Slic3r/App/Yoga/Icon.hpp"
#include "Slic3r/App/Yoga/Text.hpp"

#include "Slic3r/Domain/ElementRef.hpp"
#include "Slic3r/Domain/ModelObject.hpp"

#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Biz/ObjectList/ObjectListInteractor.hpp"
#include "Slic3r/Biz/I18N.hpp"

#include <fmt/format.h>

namespace Slic3r::App::ObjectList {

using namespace Yoga;

namespace {
// The dragged instances are the selected ones, so the payload carries no data.
const std::string instances_dnd_key = "Instances";

std::string instance_name(const Biz::ObjectList::Instance& instance)
{
    return fmt::format("{} {}", Biz::_u8L("Instance"), instance.ordinal_id);
}
} // namespace

InstancesButton::InstancesButton(CollapsibleArea* collapsible_item) :
    TreeNodeButton(NodeLevel::SubObject, collapsible_item)
{
    set_object_name("InstancesButton");
    add_icon(this, Render::Icon::InstancesIcon);
    emplace_back<Text>(Biz::_u8L("Instances"));
    m_counter = emplace_back<Text>("None");
}

void InstancesButton::update_counter(size_t instances_count)
{
    m_counter->set_text(fmt::format("({})", instances_count));
    update_state();
}

InstanceButton::InstanceButton(
    size_t index,
    const Biz::ObjectList::Instance& state,
    Biz::ProjectInteractor& project_interactor,
    ContextMenuRequester& context_menu_requester
) :
    Biz::DataObserver<Biz::ObjectList::Instance>(index, state),
    LeafButton(NodeLevel::SubObject),
    m_project_interactor(project_interactor)
{
    Biz::Scene::SceneInteractor& scene_interactor = project_interactor.scene_interactor();

    set_object_name("InstanceButton");
    set_allow_overlap(true);
    set_draggable(true);
    set_dnd_payload(DnDPayload{.type{instances_dnd_key}});

    Paddings paddings = content_padding().source;
    paddings.right    = paddings.right + 25_fpx;
    set_content_padding(paddings);

    add_icon(this, Render::Icon::ObjectIcon);

    m_name = emplace_back<Text>(instance_name(state));
    m_name->set_flex_grow(1.f);

    m_printable_button = add_printable_button(
        this,
        PrintableItem::Instance,
        state.printable,
        [this, &scene_interactor](bool printable)
        {
            scene_interactor
                .set_printable({this->state()->object_id, this->state()->id}, printable);
        },
        [this]() { update_printable_visibility(); }
    );

    callbacks().action = [this, &project_interactor]()
    { select_row(project_interactor, list_row()); };
    callbacks().secondary_action = [this, &project_interactor, &context_menu_requester]()
    {
        request_context_menu(
            project_interactor,
            context_menu_requester,
            checked(),
            list_row()
        );
    };

    set_checked(state.selected);
}

void InstanceButton::on_data_update()
{
    m_name->set_text(instance_name(*state()));
    m_printable_button->set_checked(state()->printable);
    set_checked(state()->selected);
}

void InstanceButton::on_view_will_be_removed()
{
    // A removed row is not rendered anymore, so render() does not finish its drag.
    remove_drag_ghost();
}

void InstanceButton::render(const Vec2f& pos, const Vec2f& size)
{
    // The drag is about to start, by the same condition as in the base render: decided once per
    // press. The whole selection is dragged, so this row is made a part of it. If it can't be
    // extracted then, nothing is selected and the press stays a click.
    if (pressed() && !m_drag_decided && ImGui::IsMouseDragging(primary_button())) {
        m_drag_decided = true;
        set_draggable(
            m_project_interactor.scene_interactor().object_list_interactor()
                .select_row_for_extraction(list_row(), checked(), held_click_modifier())
        );
    }

    const bool was_dragged = dragged();
    LeafButton::render(pos, size);

    // The base render shows a dragged row only at the cursor, but the row stays in the list.
    if (dragged()) {
        render_item_end(pos, size);
    }
    if (dragged() != was_dragged) {
        if (dragged()) {
            create_drag_ghost();
        } else {
            remove_drag_ghost();
        }
    }
    if (m_drag_decided && !pressed()) {
        m_drag_decided = false;
        set_draggable(true);
    }
}

void InstanceButton::render_drag_preview(const Vec2f& pos, const Vec2f& size)
{
    if (m_drag_ghost) {
        m_drag_ghost->render_at(pos);
    }
}

Biz::ObjectList::ListRow InstanceButton::list_row() const
{
    return {
        Biz::ObjectList::ListRow::Kind::Instance,
        state()->bed_id,
        state()->object_id,
        state()->id
    };
}

void InstanceButton::create_drag_ghost()
{
    remove_drag_ghost();

    // Only instances of one object can be extracted, so the selection holds just them.
    const size_t instances_count =
        m_project_interactor.scene_interactor().object_selection().elements.size();
    m_drag_ghost = emplace_back<GhostItem>(Render::Icon::ObjectIcon, instances_count);
}

void InstanceButton::remove_drag_ghost()
{
    if (m_drag_ghost) {
        remove(m_drag_ghost);
        m_drag_ghost = nullptr;
    }
}

void InstanceButton::hovered_updated_internal()
{
    RectangleButton::hovered_updated_internal();
    update_printable_visibility();
}

void InstanceButton::update_printable_visibility()
{
    m_printable_button->set_visible(
        !state()->printable || hovered() || m_printable_button->hovered()
    );
}

InstancesItem::InstancesItem(
    size_t object_id,
    Biz::ProjectInteractor& project_interactor,
    ContextMenuRequester& context_menu_requester,
    std::function<Biz::ObjectList::ListRow()> get_row
) :
    m_object_id(object_id),
    m_project_interactor(project_interactor)
{
    set_orientation(Orientation::Vertical);

    m_instances_list_view = emplace_back<InstanceListView>(
        InstanceListViewFactory(project_interactor, context_menu_requester)
    );
    m_instances_list_view->set_orientation(Orientation::Vertical);
    m_instances_list_view->callbacks().has_content = [this]()
    { return m_instances_list_view->list_item_count() > 0; };

    m_instances_button = emplace<InstancesButton>(0, m_instances_list_view);
    m_instances_button->callbacks().action = [&project_interactor, get_row]()
    { select_row(project_interactor, get_row()); };
}

bool InstancesItem::has_visible_content() const
{
    Domain::ModelObject* object =
        m_project_interactor.selected_project().find_object_by_id(m_object_id);
    return m_instances_list_view->list_item_count() > 1 || (object && object->instances.size() > 1);
}

void
InstancesItem::set_source_list(std::weak_ptr<Biz::ObjectList::InstanceObservableList> instance_list)
{
    m_instances_list_view->set_source_list(instance_list);
    m_instances_button->update_counter(m_instances_list_view->list_item_count());
    set_visible(has_visible_content());
}

ExtractInstancesDropArea::ExtractInstancesDropArea(Biz::ProjectInteractor& project_interactor) :
    m_project_interactor(project_interactor)
{
    set_object_name("ExtractInstancesDropArea");
    set_content_apply_window_alpha(true);
    set_background_color(Platform::Color::ButtonTransparent);
    set_rounding(0.f);
    set_flex_grow(1.f);
    set_flex_shrink(0);
    // At least one row high, so there is a place to drop also below a list filling its area.
    set_min_height(28_fpx);

    Text* label =
        emplace_back<Text>(Biz::_u8L("Drop instance(s) here to be separated to object(s)"));
    label->set_text_color(
        m_theme->color_imgui(Platform::Color::Text, Platform::ColorGroup::Disabled)
    );
    label->set_self_align(YGAlignCenter);

    set_droppable(true);
    set_accepted_keys({instances_dnd_key});
    set_visible(false);
}

void ExtractInstancesDropArea::dnd_accepted_internal(const DnDPayload& dnd_payload)
{
    Biz::Scene::SceneInteractor& scene_interactor = m_project_interactor.scene_interactor();
    if (!scene_interactor.can_extract_selected_instances()) {
        return;
    }

    scene_interactor.extract_selected_instances();
    m_project_interactor.undo_provider().take_snapshot(Biz::UndoSnapshotType::SetAsSeparateObject);
}

void ExtractInstancesDropArea::dnd_key_accepted_changed_internal(bool could_accept)
{
    set_visible(could_accept);
}

void ExtractInstancesDropArea::dnd_could_accept_changed_internal(bool could_accept)
{
    // Highlighted as a hovered row, but only if the drop would extract the dragged instances.
    const bool highlighted =
        could_accept && m_project_interactor.scene_interactor().can_extract_selected_instances();
    set_background_color(m_theme->color_imgui(
        Platform::Color::ButtonTransparent,
        highlighted ? Platform::ColorGroup::Hovered : Platform::ColorGroup::Default
    ));
}

} // namespace Slic3r::App::ObjectList
