#include "Slic3r/App/Lua/PluginDialog.hpp"

#include "PluginTestUtils.hpp"

#include <catch2/catch_test_macros.hpp>

#include <Slic3r/App/Yoga/InputTextField.hpp>
#include <Slic3r/App/Yoga/LayoutButton.hpp>
#include <Slic3r/App/Yoga/SliderWithInput.hpp>
#include <Slic3r/App/Yoga/Text.hpp>

#include <Slic3r/App/Yoga/TestUtils/YogaComponentFixture.hpp>

#include <algorithm>
#include <list>
#include <string>
#include <vector>

using namespace Slic3r::App;
using namespace Slic3r::App::Lua;

namespace {

struct PluginDialogFixture : public YogaComponentFixture
{
    PluginDialogFixture()
    {
        Slic3r::Domain::FontDescriptor arial{};
        arial.name = "Arial";
        arial.path = "arial.ttf";
        dialog     = window->emplace_back<PluginDialog>(
            [this](const PluginMeta&, const PluginParamValueMap& values) { result = values; },
            Slic3r::Domain::FontList{arial},
            "Arial"
        );
        dialog->attach_to_center();
    }

    void settle()
    {
        render();
        render();
        render();
    }

    void open(const std::string& params, const PluginParamValueMap& values = {})
    {
        const auto parsed = parse_plugin(params);
        INFO((parsed.has_value() ? std::string{} : parsed.error()));
        REQUIRE(parsed.has_value());
        metas.push_back(parsed->meta());
        dialog->show_plugin(metas.back(), values);
        settle();
    }

    static void collect(Yoga::Item* item, const std::string& name, std::vector<Yoga::Item*>& found)
    {
        if (item->base_object_name() == name) {
            found.push_back(item);
        }
        for (Yoga::Item* child : item->items()) {
            // Children that are not items, for example tooltips, are listed as nullptr.
            if (child) {
                collect(child, name, found);
            }
        }
    }

    std::vector<Yoga::Item*> find_all(const std::string& name) const
    {
        std::vector<Yoga::Item*> found;
        collect(dialog->content_item(), name, found);
        return found;
    }

    Yoga::Item* find(const std::string& name) const
    {
        const auto found = find_all(name);
        INFO(name);
        REQUIRE(found.size() == 1);
        return found.front();
    }

    /// Rows are in the order of the params.
    Yoga::Item* row(const std::string& param) const
    {
        const auto rows    = find_all("PluginParamRow");
        const auto& params = metas.back().params;
        INFO(param);
        REQUIRE(rows.size() == params.size());
        const auto it = std::ranges::find(params, param, &PluginParamDef::name);
        REQUIRE(it != params.end());
        return rows[std::distance(params.begin(), it)];
    }

    /// Text of the row, nullptr when the row has none.
    Yoga::Text* label(const std::string& param) const
    {
        return dynamic_cast<Yoga::Text*>(row(param)->items().front());
    }

    template <typename T = Yoga::Item>
    T* control(const std::string& param) const
    {
        auto* result = dynamic_cast<T*>(row(param)->items().back());
        INFO(param);
        REQUIRE(result);
        return result;
    }

    Yoga::SliderWithInput* slider(const std::string& param) const
    {
        return control<Yoga::SliderWithInput>(param);
    }

    /// Number box of a slider.
    Yoga::InputTextField* slider_box(const std::string& param) const
    {
        auto* box = dynamic_cast<Yoga::InputTextField*>(slider(param)->items().front());
        REQUIRE(box);
        return box;
    }

    PluginParamValueMap run()
    {
        result.clear();
        auto* button = dynamic_cast<Yoga::LayoutButton*>(find("PluginRun"));
        REQUIRE(button);
        button->callbacks().action();
        return result;
    }

    PluginDialog* dialog = nullptr;
    PluginParamValueMap result;
    std::list<PluginMeta> metas; ///< the dialog refers to the metadata while it is open
};

} // namespace

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: float slider", "[plugin]")
{
    open("{name='w', label='Width', type='float', min=0.8, max=2.0, step=0.1, default=1.5}");
    CHECK(slider_box("w")->text() == "1.5");
    CHECK(std::get<double>(run().at("w")) == 1.5);

    slider("w")->set_value(1.23);
    CHECK(slider_box("w")->text() == "1.2");
    CHECK(std::get<double>(run().at("w")) == 1.2);

    slider("w")->set_value(9.);
    CHECK(std::get<double>(run().at("w")) == 2.0);
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: typing into the slider box", "[plugin]")
{
    open("{name='w', label='Width', type='float', min=0.8, max=2.0, step=0.5 - 0.1, default=1.6}");
    const auto type = [this](const std::string& text)
    {
        slider_box("w")->set_text(text);
        slider_box("w")->callbacks().text_edited();
    };
    // Steps of 0.4: 0.8, 1.2, 1.6, 2.0
    type("1.3");
    CHECK(slider_box("w")->text() == "1.2");
    CHECK(std::get<double>(run().at("w")) == 1.2);
    type("1.1");
    CHECK(slider_box("w")->text() == "1.2");
    CHECK(std::get<double>(run().at("w")) == 1.2);
    type("9");
    CHECK(slider_box("w")->text() == "2.0");
    CHECK(std::get<double>(run().at("w")) == 2.0);
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: int slider", "[plugin]")
{
    open("{name='align', label='Align', type='int', min=-1, max=1, default=0}");
    CHECK(slider_box("align")->text() == "0");
    CHECK(std::get<int>(run().at("align")) == 0);
    slider("align")->set_value(-1.);
    CHECK(slider_box("align")->text() == "-1");
    CHECK(std::get<int>(run().at("align")) == -1);
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: slider decimals", "[plugin]")
{
    open("{name='w', type='float', min=0.25, max=1.25, step=0.5, default=0.25}");
    CHECK(slider_box("w")->text() == "0.25");
    CHECK(std::get<double>(run().at("w")) == 0.25);
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: slider unit", "[plugin]")
{
    open("{name='w', label='Width', type='float', min=0, max=1, step=0.5, unit='mm'}");
    CHECK(slider("w")->unit() == "mm");
    REQUIRE(label("w"));
    CHECK(label("w")->text() == "Width");
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: slider range labels", "[plugin]")
{
    open(R"(
        {name='a', type='int', min=0, max=5, show_range=true},
        {name='b', type='int', min=0, max=5}
    )");
    CHECK(slider("a")->range_labels_visible());
    CHECK_FALSE(slider("b")->range_labels_visible());
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: slider start value", "[plugin]")
{
    SECTION("minimum without a default")
    {
        open("{name='w', type='float', min=0.8, max=2.0, step=0.1}");
        CHECK(slider_box("w")->text() == "0.8");
        CHECK(std::get<double>(run().at("w")) == 0.8);
    }
    SECTION("last value")
    {
        open("{name='w', type='float', min=0.8, max=2.0, step=0.1, default=1}", {{"w", 1.7}});
        CHECK(std::get<double>(run().at("w")) == 1.7);
    }
    SECTION("zero")
    {
        open("{name='w', type='int', min=0, max=3}");
        CHECK(slider_box("w")->text() == "0");
    }
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: number without a range", "[plugin]")
{
    open("{name='a', type='int'}, {name='b', type='float'}");
    control<Yoga::InputTextField>("a");
    control<Yoga::InputTextField>("b");
}
