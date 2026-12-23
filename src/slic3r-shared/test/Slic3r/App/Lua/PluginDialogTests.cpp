#include "Slic3r/App/Lua/PluginDialog.hpp"

#include "PluginTestUtils.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <Slic3r/App/Yoga/ComboBox.hpp>
#include <Slic3r/App/Yoga/LayoutButton.hpp>
#include <Slic3r/App/Yoga/Text.hpp>
#include <Slic3r/App/Yoga/ToggleButton.hpp>

#include <Slic3r/App/Yoga/TestUtils/YogaComponentFixture.hpp>

#include <algorithm>
#include <list>
#include <string>
#include <vector>

using namespace Slic3r::App;
using namespace Slic3r::App::Lua;
using Catch::Matchers::WithinAbs;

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
        Yoga::Item* first = row(param)->items().front();
        if (auto* text = dynamic_cast<Yoga::Text*>(first)) {
            return text;
        }
        return first->items().empty() ? nullptr : dynamic_cast<Yoga::Text*>(first->items().front());
    }

    /// Width the label takes from the row, including the space next to it.
    float label_width(const std::string& param) const
    {
        return row(param)->items().front()->width();
    }

    template <typename T = Yoga::Item>
    T* control(const std::string& param) const
    {
        auto* result = dynamic_cast<T*>(row(param)->items().back());
        INFO(param);
        REQUIRE(result);
        return result;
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

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: dropdown labels", "[plugin]")
{
    open(R"(
        {name='shape', label='Shape', type='combobox', allowed_values={'Round', 'Square'}},
        {name='font', label='Font', type='font'},
        {name='plain', type='combobox', allowed_values={'One', 'Two'}}
    )");
    REQUIRE(label("shape"));
    CHECK(label("shape")->text() == "Shape");
    REQUIRE(label("font"));
    CHECK(label("font")->text() == "Font");
    CHECK(row("plain")->items().size() == 1);
    CHECK(control<Yoga::ComboBox>("plain")->current_label() == "One");
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: label width", "[plugin]")
{
    open(R"(
        {name='text', label='A', label_width=40, type='string'},
        {name='num', label='Longer label', label_width=40, type='int'},
        {name='combo', label='Mid', label_width=40, type='combobox', allowed_values={'One entry that is long'}},
        {name='flag', label='Toggle', label_width=40, type='bool'}
    )");
    const float left = control("text")->left();
    for (const std::string param : {"text", "num", "combo", "flag"}) {
        CAPTURE(param);
        REQUIRE(label(param));
        CHECK_THAT(label_width(param), WithinAbs(row(param)->width() * 0.4f, 1.f));
        CHECK_THAT(control(param)->left(), WithinAbs(left, 1.f));
    }
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: long label wraps", "[plugin]")
{
    open(R"(
        {name='short', label='A', label_width=20, type='int'},
        {name='long', label='A label made of quite many words', label_width=20, type='int'}
    )");
    CHECK_THAT(control("long")->left(), WithinAbs(control("short")->left(), 1.f));
    CHECK(row("long")->height() > row("short")->height() + 1.f);
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: rows without a label width", "[plugin]")
{
    open(R"(
        {name='short', label='A', type='int'},
        {name='long', label='A considerably longer label', type='int'},
        {name='flag', label='Toggle', type='bool'}
    )");
    CHECK(control("long")->left() > control("short")->left() + 10.f);
    CHECK(row("flag")->items().size() == 1);
    CHECK(control<Yoga::ToggleButton>("flag")->get_label() == "Toggle");
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: toggle label with a label width", "[plugin]")
{
    open("{name='flag', label='Toggle', label_width=40, type='bool'}");
    REQUIRE(label("flag"));
    CHECK(label("flag")->text() == "Toggle");
    CHECK(control<Yoga::ToggleButton>("flag")->get_label().empty());
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: label width per field", "[plugin]")
{
    open("{name='c', label='Label', type='int'}");
    const float plain_left   = control("c")->left();
    const float dialog_width = dialog->content_item()->width();

    open(R"(
        {name='a', label='Label', label_width=20, type='int'},
        {name='b', label='Label', label_width=40, type='int'},
        {name='c', label='Label', type='int'}
    )");
    CHECK_THAT(label_width("a"), WithinAbs(row("a")->width() * 0.2f, 1.f));
    CHECK_THAT(label_width("b"), WithinAbs(row("b")->width() * 0.4f, 1.f));
    CHECK_THAT(control("c")->left(), WithinAbs(plain_left, 1.f));
    CHECK_THAT(dialog->content_item()->width(), WithinAbs(dialog_width, 1.f));
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: values are returned unchanged", "[plugin]")
{
    open(R"(
        {name='text', label='Text', type='string', default='Hello'},
        {name='count', label='Count', type='int', default=3},
        {name='size', label='Size', type='float', default=1.5},
        {name='flag', label='Flag', type='bool', default=true},
        {name='combo', label='Combo', type='combobox', default='Two', allowed_values={'One', 'Two'}},
        {name='font', label='Font', type='font'}
    )");
    const auto values = run();
    REQUIRE(values.size() == 6);
    CHECK(std::get<std::string>(values.at("text")) == "Hello");
    CHECK(std::get<int>(values.at("count")) == 3);
    CHECK(std::get<double>(values.at("size")) == 1.5);
    CHECK(std::get<bool>(values.at("flag")));
    CHECK(std::get<std::string>(values.at("combo")) == "Two");
    CHECK(std::get<Slic3r::Domain::FontDescriptor>(values.at("font")).name == "Arial");
}
