#include <catch2/catch_test_macros.hpp>

#include <Slic3r/App/Yoga/AbstractButton.hpp>
#include <Slic3r/App/Yoga/LambdaItem.hpp>

#include <Slic3r/App/Yoga/TestUtils/YogaComponentFixture.hpp>

using namespace Slic3r::App::Yoga;

// A point clearly outside any normally positioned button.
static constexpr float pos_out_x = 10.f;
static constexpr float pos_out_y = 10.f;

// Helper: parent a new AbstractButton to the fixture's window with a fixed size
// and margin so that Yoga places it at (200, 200) with size (200 x 40).
static AbstractButton* make_button(YogaComponentFixture& f)
{
    AbstractButton* btn = f.window->emplace_back<AbstractButton>();
    btn->set_width(200.f);
    btn->set_height(40.f);
    btn->set_margin(Margins(200.f, 200.f, 0.f, 0.f));
    return btn;
}

// Helper: give the window keyboard focus by clicking its empty area, so that Tab starts navigating.
static void focus_window(YogaComponentFixture& f)
{
    f.render();
    f.simulate_click(pos_out_x, pos_out_y);
}

TEST_CASE_METHOD(YogaComponentFixture, "AbstractButton: action callback fires on left click")
{
    AbstractButton* btn = make_button(*this);

    int call_count         = 0;
    btn->callbacks().action = [&] { ++call_count; };

    render(); // compute Yoga layout after adding button
    const Vec2f pos = btn->get_global_pos();
    const float cx  = pos.x() + btn->width() * 0.5f;
    const float cy  = pos.y() + btn->height() * 0.5f;

    simulate_click(cx, cy);

    REQUIRE(call_count == 1);
}

TEST_CASE_METHOD(YogaComponentFixture, "AbstractButton: secondary_action fires on right click")
{
    AbstractButton* btn = make_button(*this);

    int call_count                   = 0;
    btn->callbacks().secondary_action = [&] { ++call_count; };

    render();
    const Vec2f pos = btn->get_global_pos();
    const float cx  = pos.x() + btn->width() * 0.5f;
    const float cy  = pos.y() + btn->height() * 0.5f;

    simulate_click(cx, cy, ImGuiMouseButton_Right);

    REQUIRE(call_count == 1);
}

TEST_CASE_METHOD(YogaComponentFixture, "AbstractButton: action does not fire when disabled")
{
    AbstractButton* btn = make_button(*this);

    int call_count         = 0;
    btn->callbacks().action = [&] { ++call_count; };
    btn->set_enabled(false);

    render();
    const Vec2f pos = btn->get_global_pos();
    const float cx  = pos.x() + btn->width() * 0.5f;
    const float cy  = pos.y() + btn->height() * 0.5f;

    simulate_click(cx, cy);

    REQUIRE(call_count == 0);
}

TEST_CASE_METHOD(YogaComponentFixture, "AbstractButton: hovered is true when mouse is over button")
{
    AbstractButton* btn = make_button(*this);

    render();
    const Vec2f pos = btn->get_global_pos();
    const float cx  = pos.x() + btn->width() * 0.5f;
    const float cy  = pos.y() + btn->height() * 0.5f;

    mouse_move(cx, cy);
    render();

    REQUIRE(btn->hovered());
}

TEST_CASE_METHOD(YogaComponentFixture, "AbstractButton: hovered is false when mouse leaves button")
{
    AbstractButton* btn = make_button(*this);

    render();
    const Vec2f pos = btn->get_global_pos();
    const float cx  = pos.x() + btn->width() * 0.5f;
    const float cy  = pos.y() + btn->height() * 0.5f;

    mouse_move(cx, cy);
    render();
    REQUIRE(btn->hovered());

    mouse_move(pos_out_x, pos_out_y);
    render();
    REQUIRE_FALSE(btn->hovered());
}

TEST_CASE_METHOD(YogaComponentFixture, "AbstractButton: hovered_changed fires with correct values")
{
    AbstractButton* btn = make_button(*this);

    std::vector<bool> events;
    btn->callbacks().hovered_changed = [&](bool v) { events.push_back(v); };

    render();
    const Vec2f pos = btn->get_global_pos();
    const float cx  = pos.x() + btn->width() * 0.5f;
    const float cy  = pos.y() + btn->height() * 0.5f;

    mouse_move(cx, cy);
    render(); // hover in
    mouse_move(pos_out_x, pos_out_y);
    render(); // hover out

    REQUIRE(events.size() == 2);
    REQUIRE(events[0] == true);
    REQUIRE(events[1] == false);
}

TEST_CASE_METHOD(YogaComponentFixture, "AbstractButton: checkable button toggles checked on click")
{
    AbstractButton* btn = make_button(*this);
    btn->set_checkable(true);
    REQUIRE_FALSE(btn->checked());

    render();
    const Vec2f pos = btn->get_global_pos();
    const float cx  = pos.x() + btn->width() * 0.5f;
    const float cy  = pos.y() + btn->height() * 0.5f;

    simulate_click(cx, cy);
    REQUIRE(btn->checked());

    render();
    simulate_click(cx, cy);
    REQUIRE_FALSE(btn->checked());
}

TEST_CASE_METHOD(YogaComponentFixture, "AbstractButton: checked_changed fires with correct value")
{
    AbstractButton* btn = make_button(*this);
    btn->set_checkable(true);

    std::vector<bool> events;
    btn->callbacks().checked_changed = [&](bool v) { events.push_back(v); };

    render();
    const Vec2f pos = btn->get_global_pos();
    const float cx  = pos.x() + btn->width() * 0.5f;
    const float cy  = pos.y() + btn->height() * 0.5f;

    simulate_click(cx, cy); // check
    render();
    simulate_click(cx, cy); // uncheck

    REQUIRE(events.size() == 2);
    REQUIRE(events[0] == true);
    REQUIRE(events[1] == false);
}

TEST_CASE_METHOD(YogaComponentFixture, "AbstractButton: action does not fire when click is outside button")
{
    AbstractButton* btn = make_button(*this);

    int call_count         = 0;
    btn->callbacks().action = [&] { ++call_count; };

    render();
    simulate_click(pos_out_x, pos_out_y); // click outside button

    REQUIRE(call_count == 0);
}

TEST_CASE_METHOD(YogaComponentFixture, "AbstractButton: action fires on keyboard activation")
{
    AbstractButton* btn = make_button(*this);

    int call_count          = 0;
    btn->callbacks().action = [&] { ++call_count; };

    render();
    const Vec2f pos = btn->get_global_pos();
    simulate_click(pos.x() + btn->width() * 0.5f, pos.y() + btn->height() * 0.5f);
    REQUIRE(call_count == 1);

    key_tap(ImGuiKey_DownArrow); // shows the nav cursor on the clicked button
    key_tap(ImGuiKey_Enter);
    REQUIRE(call_count == 2);

    key_tap(ImGuiKey_Space);
    REQUIRE(call_count == 3);

    btn->set_enabled(false);
    key_tap(ImGuiKey_Enter);
    REQUIRE(call_count == 3);
}

namespace {
/** @brief Renders a preview of its own instead of the button while dragged. */
class PreviewButton : public AbstractButton
{
public:
    int preview_count{0};

protected:
    void render_drag_preview(const Vec2f& pos, const Vec2f& size) override
    {
        ++preview_count;
        ImGui::Dummy(to_im(Vec2f(120.f, 90.f)));
    }
};

/** @brief Makes @p btn a 200 x 40 drag source placed at (200, 200). */
void make_draggable(AbstractButton* btn)
{
    btn->set_width(200.f);
    btn->set_height(40.f);
    btn->set_margin(Margins(200.f, 200.f, 0.f, 0.f));
    btn->set_draggable(true);
    btn->set_dnd_payload(DnDPayload{.type{"Key"}});
}

/** @brief Moves the pressed mouse beyond the drag threshold, staying over a 200 px wide button. */
void drag_from(YogaComponentFixture& f, float x, float y)
{
    for (float offset = 20.f; offset <= 60.f; offset += 20.f) {
        f.mouse_move(x + offset, y);
        f.render();
    }
}
} // namespace

TEST_CASE_METHOD(YogaComponentFixture, "AbstractButton: dragged while its payload is dragged")
{
    AbstractButton* btn = window->emplace_back<AbstractButton>();
    make_draggable(btn);

    int action_count        = 0;
    btn->callbacks().action = [&] { ++action_count; };

    render();
    const Vec2f pos = btn->get_global_pos();
    const float cx  = pos.x() + btn->width() * 0.5f;
    const float cy  = pos.y() + btn->height() * 0.5f;

    mouse_move(cx, cy);
    render();
    mouse_down();
    render();
    // Pressed, but not dragged yet.
    REQUIRE(btn->pressed());
    REQUIRE_FALSE(btn->dragged());

    drag_from(*this, cx, cy);
    REQUIRE(btn->dragged());

    mouse_up();
    render();
    render();
    REQUIRE_FALSE(btn->dragged());
    REQUIRE(action_count == 0); // a drag is not a click
}

TEST_CASE_METHOD(
    YogaComponentFixture,
    "AbstractButton: the button itself is rendered at the cursor while dragged"
)
{
    AbstractButton* btn = window->emplace_back<AbstractButton>();
    make_draggable(btn);

    int content_count = 0;
    Vec2f content_pos{0.f, 0.f};
    LambdaItem* content = btn->emplace_back<LambdaItem>(
        [&](Vec2f pos, Vec2f)
        {
            ++content_count;
            content_pos = pos;
        }
    );
    content->set_width(50.f);
    content->set_height(20.f);

    render();
    const Vec2f in_place_pos = content_pos;
    const Vec2f pos          = btn->get_global_pos();
    const float cx           = pos.x() + btn->width() * 0.5f;
    const float cy           = pos.y() + btn->height() * 0.5f;

    mouse_move(cx, cy);
    render();
    mouse_down();
    render();
    drag_from(*this, cx, cy);
    REQUIRE(btn->dragged());

    // Rendered once per frame: at the cursor, not in its place.
    const int dragged_content_count = content_count;
    mouse_move(cx + 80.f, cy + 80.f);
    render();
    REQUIRE(content_count == dragged_content_count + 1);
    REQUIRE((content_pos - in_place_pos).norm() > 1.f);

    mouse_up();
    render();
    render();
    REQUIRE((content_pos - in_place_pos).norm() < 1.f);
}

TEST_CASE_METHOD(
    YogaComponentFixture,
    "AbstractButton: a derived button renders its own drag preview"
)
{
    PreviewButton* btn = window->emplace_back<PreviewButton>();
    make_draggable(btn);

    int content_count = 0;
    btn->emplace_back<LambdaItem>([&](Vec2f, Vec2f) { ++content_count; });

    render();
    const Vec2f pos = btn->get_global_pos();
    const float cx  = pos.x() + btn->width() * 0.5f;
    const float cy  = pos.y() + btn->height() * 0.5f;

    mouse_move(cx, cy);
    render();
    mouse_down();
    render();
    REQUIRE(btn->preview_count == 0);

    drag_from(*this, cx, cy);
    REQUIRE(btn->dragged());

    const int dragged_content_count = content_count;
    const int dragged_preview_count = btn->preview_count;
    mouse_move(cx + 80.f, cy + 80.f);
    render();
    REQUIRE(content_count == dragged_content_count);
    REQUIRE(btn->preview_count == dragged_preview_count + 1);

    // Rendered in its place again after the drag.
    mouse_up();
    render();
    render();
    REQUIRE(content_count > dragged_content_count);
    REQUIRE(btn->preview_count == dragged_preview_count + 1);
}

TEST_CASE_METHOD(
    YogaComponentFixture,
    "AbstractButton: a press made not draggable stays a click"
)
{
    AbstractButton* btn = window->emplace_back<AbstractButton>();
    make_draggable(btn);

    int action_count        = 0;
    btn->callbacks().action = [&] { ++action_count; };

    render();
    const Vec2f pos = btn->get_global_pos();
    const float cx  = pos.x() + btn->width() * 0.5f;
    const float cy  = pos.y() + btn->height() * 0.5f;

    // Pressed and moved beyond the drag threshold, but released still over the button.
    const auto press_move_release = [&](bool draggable)
    {
        mouse_move(cx, cy);
        render();
        mouse_down();
        render();
        // Decided during the press, before the drag starts.
        btn->set_draggable(draggable);
        drag_from(*this, cx, cy);
        const bool dragged = btn->dragged();
        mouse_up();
        render();
        render();
        return dragged;
    };

    REQUIRE_FALSE(press_move_release(false));
    REQUIRE(action_count == 1);

    REQUIRE(press_move_release(true));
    REQUIRE(action_count == 1);
}

TEST_CASE_METHOD(YogaComponentFixture, "AbstractButton: a click is not a drag")
{
    PreviewButton* btn = window->emplace_back<PreviewButton>();
    make_draggable(btn);

    int action_count        = 0;
    btn->callbacks().action = [&] { ++action_count; };

    render();
    const Vec2f pos = btn->get_global_pos();
    const float cx  = pos.x() + btn->width() * 0.5f;
    const float cy  = pos.y() + btn->height() * 0.5f;

    simulate_click(cx, cy);

    REQUIRE(action_count == 1);
    REQUIRE(btn->preview_count == 0);
    REQUIRE_FALSE(btn->dragged());
}

TEST_CASE_METHOD(
    YogaComponentFixture,
    "AbstractButton: dragged payload is accepted by a drop target"
)
{
    AbstractButton* source = window->emplace_back<AbstractButton>();
    make_draggable(source);

    AbstractButton* target = window->emplace_back<AbstractButton>();
    target->set_width(200.f);
    target->set_height(40.f);
    target->set_droppable(true);
    target->set_accepted_keys({"Key"});

    std::vector<std::string> events;
    target->callbacks().dnd_accepted = [&](const DnDPayload& payload)
    { events.push_back("accepted " + payload.type); };

    render();
    const Vec2f source_pos = source->get_global_pos();
    const Vec2f target_pos = target->get_global_pos();
    const float sx         = source_pos.x() + source->width() * 0.5f;
    const float sy         = source_pos.y() + source->height() * 0.5f;
    const float tx         = target_pos.x() + target->width() * 0.5f;
    const float ty         = target_pos.y() + target->height() * 0.5f;

    mouse_move(sx, sy);
    render();
    mouse_down();
    render();
    mouse_move(sx + 30.f, sy + 30.f);
    render();
    mouse_move(tx, ty);
    render();
    render();
    REQUIRE(source->dragged());
    REQUIRE(events.empty());

    mouse_up();
    render();

    REQUIRE(events == std::vector<std::string>{"accepted Key"});
}

TEST_CASE_METHOD(YogaComponentFixture, "AbstractButton: Enter and Space press the navigated button")
{
    AbstractButton* btn = make_button(*this);
    btn->set_checkable(true);

    int action_count                  = 0;
    int secondary_count               = 0;
    btn->callbacks().action           = [&] { ++action_count; };
    btn->callbacks().secondary_action = [&] { ++secondary_count; };

    focus_window(*this);
    key_tap(ImGuiKey_Tab);

    key_tap(ImGuiKey_Enter);
    REQUIRE(action_count == 1);
    REQUIRE(btn->checked());

    key_tap(ImGuiKey_Space);
    REQUIRE(action_count == 2);
    REQUIRE_FALSE(btn->checked());
    REQUIRE(secondary_count == 0);
}

TEST_CASE_METHOD(YogaComponentFixture, "AbstractButton: Enter does not press a disabled button")
{
    AbstractButton* btn = make_button(*this);

    int call_count          = 0;
    btn->callbacks().action = [&] { ++call_count; };

    focus_window(*this);
    key_tap(ImGuiKey_Tab);
    btn->set_enabled(false);
    key_tap(ImGuiKey_Enter);

    REQUIRE(call_count == 0);
}

TEST_CASE_METHOD(YogaComponentFixture, "AbstractButton: Tab skips a button without tab stop")
{
    AbstractButton* skipped = make_button(*this);
    AbstractButton* target  = make_button(*this);
    skipped->set_tab_stop(false);

    int skipped_count           = 0;
    int target_count            = 0;
    skipped->callbacks().action = [&] { ++skipped_count; };
    target->callbacks().action  = [&] { ++target_count; };

    focus_window(*this);
    key_tap(ImGuiKey_Tab);
    key_tap(ImGuiKey_Enter);

    REQUIRE(skipped_count == 0);
    REQUIRE(target_count == 1);
}

TEST_CASE_METHOD(YogaComponentFixture, "AbstractButton: Tab stops at buttons in order")
{
    AbstractButton* first  = make_button(*this);
    AbstractButton* second = make_button(*this);

    int first_count            = 0;
    int second_count           = 0;
    first->callbacks().action  = [&] { ++first_count; };
    second->callbacks().action = [&] { ++second_count; };

    focus_window(*this);
    key_tap(ImGuiKey_Tab);
    key_tap(ImGuiKey_Enter);
    REQUIRE(first_count == 1);
    REQUIRE(second_count == 0);

    key_tap(ImGuiKey_Tab);
    key_tap(ImGuiKey_Enter);
    REQUIRE(first_count == 1);
    REQUIRE(second_count == 1);
}
