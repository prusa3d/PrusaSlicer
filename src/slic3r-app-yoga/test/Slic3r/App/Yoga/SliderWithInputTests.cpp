#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <Slic3r/App/Yoga/InputTextField.hpp>
#include <Slic3r/App/Yoga/Slider.hpp>
#include <Slic3r/App/Yoga/SliderWithInput.hpp>
#include <Slic3r/App/Yoga/Text.hpp>

#include <Slic3r/App/Yoga/TestUtils/YogaComponentFixture.hpp>

#include <string>
#include <vector>

using namespace Slic3r::App::Yoga;
using Catch::Matchers::WithinAbs;

namespace {

struct SliderWithInputFixture : public YogaComponentFixture
{
    SliderWithInputFixture()
    {
        slider = window->emplace_back<SliderWithInput>("mm");
        slider->set_width(300.f);
        slider->set_flex_shrink(0.f);
        slider->set_input_width(60.);
        slider->set_begin_value(0.8);
        slider->set_end_value(2.0);
        slider->set_step(0.1);
        slider->set_validator_precision(1);
        slider->set_value(1.5);
        settle();
    }

    void settle()
    {
        render();
        render();
    }

    template <typename T>
    T* child() const
    {
        for (Item* item : slider->items()) {
            if (auto* result = dynamic_cast<T*>(item)) {
                return result;
            }
        }
        return nullptr;
    }

    Text* text(const std::string& name) const
    {
        for (Item* item : slider->items()) {
            if (item && item->base_object_name() == name) {
                return dynamic_cast<Text*>(item);
            }
        }
        return nullptr;
    }

    Text* begin_label() const { return text("SliderBeginLabel"); }
    Text* end_label() const { return text("SliderEndLabel"); }

    SliderWithInput* slider = nullptr;
};

} // namespace

TEST_CASE_METHOD(SliderWithInputFixture, "SliderWithInput: range labels are off by default", "[yoga]")
{
    CHECK_FALSE(slider->range_labels_visible());
    REQUIRE(begin_label());
    REQUIRE(end_label());
    CHECK_FALSE(begin_label()->is_visible());
    CHECK_FALSE(end_label()->is_visible());
}

TEST_CASE_METHOD(SliderWithInputFixture, "SliderWithInput: range labels surround the track", "[yoga]")
{
    slider->set_range_labels_visible(true);
    settle();

    CHECK(slider->range_labels_visible());
    CHECK(begin_label()->text() == "0.8");
    CHECK(end_label()->text() == "2.0");

    // The unit is the first text, it stands between the box and the begin label.
    const std::vector<const Item*> ordered{
        child<InputTextField>(), child<Text>(), begin_label(), child<Slider>(), end_label()
    };
    REQUIRE(child<Text>()->text() == "mm");
    const float center = ordered.front()->top() + ordered.front()->height() * 0.5f;
    for (size_t i = 0; i < ordered.size(); ++i) {
        CAPTURE(i);
        CHECK(ordered[i]->width() > 0.f);
        CHECK_THAT(ordered[i]->top() + ordered[i]->height() * 0.5f, WithinAbs(center, 1.f));
        if (i > 0) {
            CHECK(ordered[i]->left() >= ordered[i - 1]->left() + ordered[i - 1]->width());
        }
    }
    CHECK(end_label()->left() + end_label()->width() <= slider->width() + 1.f);
}

TEST_CASE_METHOD(
    SliderWithInputFixture,
    "SliderWithInput: range labels follow the range and precision",
    "[yoga]"
)
{
    slider->set_range_labels_visible(true);
    slider->set_end_value(3.);
    CHECK(end_label()->text() == "3.0");
    slider->set_validator_precision(2);
    CHECK(begin_label()->text() == "0.80");
    CHECK(end_label()->text() == "3.00");
}

TEST_CASE_METHOD(SliderWithInputFixture, "SliderWithInput: range labels do not affect the value", "[yoga]")
{
    int changes = 0;
    slider->callbacks().value_changed = [&changes](double) { ++changes; };
    slider->set_range_labels_visible(true);
    settle();
    CHECK(slider->value() == 1.5);
    CHECK(changes == 0);
}
