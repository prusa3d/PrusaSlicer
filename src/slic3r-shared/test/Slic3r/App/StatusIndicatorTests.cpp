#include <catch2/catch_test_macros.hpp>

#include <Slic3r/App/StatusIndicator.hpp>
#include <Slic3r/App/Yoga/LayoutButton.hpp>

#include <Slic3r/App/Yoga/TestUtils/YogaComponentFixture.hpp>

using namespace Slic3r::App;

TEST_CASE_METHOD(
    YogaComponentFixture,
    "StatusIndicator is visible only with a status",
    "[StatusIndicator]"
)
{
    StatusIndicator* indicator = window->emplace_back<StatusIndicator>();
    CHECK_FALSE(indicator->is_visible());

    indicator->set_status(StatusIndicator::Status::Warning);
    CHECK(indicator->is_visible());
    CHECK(indicator->status() == StatusIndicator::Status::Warning);

    indicator->set_status(std::nullopt);
    CHECK_FALSE(indicator->is_visible());
}

TEST_CASE_METHOD(
    YogaComponentFixture,
    "StatusIndicator sits in the top-right corner without taking space",
    "[StatusIndicator]"
)
{
    Yoga::Item* parent = window->emplace_back<Yoga::Item>();
    parent->set_width(100.f);
    parent->set_height(40.f);
    parent->set_padding(10.f);
    Yoga::Item* sibling = parent->emplace_back<Yoga::Item>();
    sibling->set_flex_grow(1);

    StatusIndicator* indicator = parent->emplace_back<StatusIndicator>();
    indicator->set_status(StatusIndicator::Status::Success);
    render();

    CHECK(indicator->top() == 0.f);
    CHECK(indicator->left() + indicator->width() == parent->width());
    CHECK(indicator->width() > 0.f);
    CHECK(indicator->width() == indicator->height());
    CHECK(sibling->width() == 80.f);
}

TEST_CASE_METHOD(
    YogaComponentFixture,
    "StatusIndicator leaves the mouse to the button under it",
    "[StatusIndicator]"
)
{
    Yoga::LayoutButton* button = window->emplace_back<Yoga::LayoutButton>("Label");
    button->set_width(100.f);
    button->set_height(40.f);
    int clicks                 = 0;
    button->callbacks().action = [&clicks] { ++clicks; };

    StatusIndicator* indicator = button->emplace_back<StatusIndicator>();
    indicator->set_status(StatusIndicator::Status::Success);

    hover(indicator);
    CHECK(button->hovered());

    mouse_down();
    render();
    mouse_up();
    render();
    CHECK(clicks == 1);
}
