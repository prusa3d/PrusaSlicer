#pragma once

#include "Slic3r/App/Yoga/Item.hpp"
#include "Slic3r/App/Yoga/ListView.hpp"
#include "Slic3r/App/ObjectList/TreeNodeButton.hpp"

#include "Slic3r/Biz/ObjectList/InstanceObservableList.hpp"
#include "Slic3r/Biz/ObjectList/ObjectListSelection.hpp"
#include "Slic3r/Biz/DataObserver.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App {

namespace Yoga {
class Text;
} // namespace Yoga

class ContextMenuRequester;

namespace ObjectList {

class InstancesButton : public TreeNodeButton
{
public:
    InstancesButton(CollapsibleArea* collapsible_item);
    void update_counter(size_t instances_count);

private:
    Yoga::Text* m_counter{nullptr};
};

class InstanceButton : public Biz::DataObserver<Biz::ObjectList::Instance>, public LeafButton
{
public:
    InstanceButton(
        size_t index,
        const Biz::ObjectList::Instance& state,
        Biz::ProjectInteractor& project_interactor,
        ContextMenuRequester& context_menu_requester
    );

    void on_data_update() override;
    void on_view_will_be_removed() override;

    void render(const Yoga::Vec2f& pos, const Yoga::Vec2f& size) override;

protected:
    void render_drag_preview(const Yoga::Vec2f& pos, const Yoga::Vec2f& size) override;

private:
    void hovered_updated_internal() override;
    void update_printable_visibility();

    Biz::ObjectList::ListRow list_row() const;

    /**
     * @brief Creates the ghost shown at the cursor while this row is dragged, with the count of
     * the dragged instances: the whole selection is dragged, not only this row.
     */
    void create_drag_ghost();
    void remove_drag_ghost();

    Yoga::Text* m_name{nullptr};
    ActionButton* m_printable_button{nullptr};
    /// Exists only while this row is dragged.
    GhostItem* m_drag_ghost{nullptr};
    /// Whether the current press starts a drag was already decided.
    bool m_drag_decided{false};
    Biz::ProjectInteractor& m_project_interactor;
};

class InstancesItem : public Yoga::Item
{
public:
    /** @param get_row The row of the "Instances" group (selects all the listed instances). */
    InstancesItem(
        size_t object_id,
        Biz::ProjectInteractor& project_interactor,
        ContextMenuRequester& context_menu_requester,
        std::function<Biz::ObjectList::ListRow()> get_row
    );
    bool has_visible_content() const;

    void set_source_list(std::weak_ptr<Biz::ObjectList::InstanceObservableList> instance_list);

private:
    using InstanceListViewFactory = Yoga::ViewFactory<
        InstanceButton,
        Biz::ObjectList::Instance,
        Biz::ProjectInteractor&,
        ContextMenuRequester&>;
    using InstanceListView = Yoga::ListView<
        InstanceButton,
        Biz::ObjectList::Instance,
        InstanceListViewFactory,
        CollapsibleArea>;

    InstancesButton* m_instances_button{nullptr};
    InstanceListView* m_instances_list_view{nullptr};

    size_t m_object_id;
    Biz::ProjectInteractor& m_project_interactor;
};

/**
 * @brief Drop target below the object list: the selected instances dragged there by an
 * InstanceButton are extracted to a separate object, as by the "Set as separate object" menu
 * command.
 * @note Present in the layout only while instances are being dragged. Placed outside the scrolled
 * rows, so it is reachable wherever the list is scrolled to.
 */
class ExtractInstancesDropArea : public Yoga::RectangleButton
{
public:
    explicit ExtractInstancesDropArea(Biz::ProjectInteractor& project_interactor);

protected:
    void dnd_accepted_internal(const Yoga::DnDPayload& dnd_payload) override;
    void dnd_key_accepted_changed_internal(bool could_accept) override;
    void dnd_could_accept_changed_internal(bool could_accept) override;

private:
    Biz::ProjectInteractor& m_project_interactor;
};

} // namespace ObjectList
} // namespace Slic3r::App
