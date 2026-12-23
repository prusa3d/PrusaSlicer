#include "Slic3r/App/Lua/PluginDialog.hpp"

#include "PluginTestUtils.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <Slic3r/App/Yoga/ComboBox.hpp>
#include <Slic3r/App/Yoga/InputTextField.hpp>
#include <Slic3r/App/Yoga/LayoutButton.hpp>
#include <Slic3r/App/Yoga/Separator.hpp>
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

    Yoga::Item* block(size_t index) const
    {
        const auto blocks = find_all("PluginParamBlock");
        REQUIRE(index < blocks.size());
        return blocks[index];
    }

    /// Texts of the direct children of the block, i.e. its heading.
    static std::vector<std::string> headings(const Yoga::Item* block)
    {
        std::vector<std::string> texts;
        for (const Yoga::Item* item : block->items()) {
            if (const auto* text = dynamic_cast<const Yoga::Text*>(item)) {
                texts.push_back(text->text());
            }
        }
        return texts;
    }

    template <typename T = Yoga::Item>
    T* control(const std::string& param) const
    {
        auto* result = dynamic_cast<T*>(row(param)->items().back());
        INFO(param);
        REQUIRE(result);
        return result;
    }

    void toggle(const std::string& param, bool checked)
    {
        control<Yoga::ToggleButton>(param)->set_checked(checked);
        settle();
    }

    void select(const std::string& param, int index)
    {
        auto* combo = control<Yoga::ComboBox>(param);
        combo->set_current_index(index);
        combo->callbacks().selection_changed(index);
        settle();
    }

    void edit(const std::string& param, const std::string& text)
    {
        auto* field = control<Yoga::InputTextField>(param);
        field->set_text(text);
        field->callbacks().text_edited();
        settle();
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

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: blocks are divided by separators", "[plugin]")
{
    open(R"(
        {type='section', label='First', params={{name='a', type='int'}}},
        {type='section', label='Second', params={{name='b', type='int'}}},
        {name='c', type='int'}
    )");
    const auto has_separator = [](const Yoga::Item* block)
    { return block->items().front()->is_visible(); };
    REQUIRE(find_all("PluginParamBlock").size() == 3);
    CHECK_FALSE(has_separator(block(0)));
    CHECK(has_separator(block(1)));
    CHECK(has_separator(block(2)));
    CHECK(headings(block(2)).empty());
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: params without sections", "[plugin]")
{
    open("{name='a', type='int', default=1}, {name='b', type='bool', default=true}");
    REQUIRE(find_all("PluginParamBlock").size() == 1);
    CHECK(headings(block(0)).empty());
    const auto values = run();
    REQUIRE(values.size() == 2);
    CHECK(std::get<int>(values.at("a")) == 1);
    CHECK(std::get<bool>(values.at("b")));
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: section", "[plugin]")
{
    open(R"(
        {name='name', label='Name', type='string'},
        {type='section', label='Size', params={{name='x', type='int'}, {name='y', type='int'}}}
    )");
    CHECK(headings(block(0)).empty());
    CHECK(headings(block(1)) == std::vector<std::string>{"Size"});
    CHECK(block(1)->is_visible());
    CHECK(row("name")->parent_item() == block(0));
    CHECK(row("x")->parent_item() == block(1));
    CHECK(row("y")->parent_item() == block(1));
    CHECK(row("x")->get_global_pos().y() > row("name")->get_global_pos().y());
    CHECK(row("y")->get_global_pos().y() > row("x")->get_global_pos().y());
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: a second plugin starts clean", "[plugin]")
{
    open("{name='a', type='int'}, {type='section', label='S', params={{name='b', type='int'}}}");
    open("{name='only', type='int', default=5}");
    CHECK(find_all("PluginParamBlock").size() == 1);
    CHECK(find_all("PluginParamRow").size() == 1);
    CHECK(row("only")->is_visible());
    const auto values = run();
    REQUIRE(values.size() == 1);
    CHECK(std::get<int>(values.at("only")) == 5);
}

namespace {

const std::string TEXT_SECTION = R"(
    {name='add_text', label='Add text', type='bool'},
    {type='section', label='Text', visible_if='add_text', params={
        {name='text', label='Text', type='string', default='Hello'},
        {name='size', label='Size', type='float', default=8}
    }}
)";

} // namespace

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: toggle shows and hides a section", "[plugin]")
{
    open(TEXT_SECTION);
    const float height = dialog->content_item()->height();
    CHECK_FALSE(block(1)->is_visible());

    toggle("add_text", true);
    CHECK(block(1)->is_visible());
    CHECK(row("text")->is_visible());
    CHECK(dialog->content_item()->height() > height + 20.f);

    toggle("add_text", false);
    CHECK_FALSE(block(1)->is_visible());
    CHECK_THAT(dialog->content_item()->height(), WithinAbs(height, 1.f));
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: dropdown shows a single field", "[plugin]")
{
    open(R"(
        {name='shape', type='combobox', allowed_values={'Round', 'Square'}},
        {name='width', type='float', visible_if='shape == "Square"'},
        {name='last', type='int'}
    )");
    CHECK_FALSE(row("width")->is_visible());
    select("shape", 1);
    CHECK(row("width")->is_visible());
    CHECK(row("last")->is_visible());
    select("shape", 0);
    CHECK_FALSE(row("width")->is_visible());
}

TEST_CASE_METHOD(
    PluginDialogFixture,
    "PluginDialog: finished number edit updates a condition",
    "[plugin]"
)
{
    open("{name='count', type='int', default=1}, {name='w', type='int', visible_if='count > 2'}");
    CHECK_FALSE(row("w")->is_visible());
    control<Yoga::InputTextField>("count")->set_text("3");
    settle();
    CHECK_FALSE(row("w")->is_visible());
    control<Yoga::InputTextField>("count")->callbacks().text_edited();
    CHECK(row("w")->is_visible());
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: hidden fields keep their value", "[plugin]")
{
    open(TEXT_SECTION);
    toggle("add_text", true);
    edit("text", "Screws");
    toggle("add_text", false);
    CHECK(std::get<std::string>(run().at("text")) == "Screws");

    open(TEXT_SECTION, {{"add_text", false}, {"text", std::string{"Nuts"}}, {"size", 8.}});
    toggle("add_text", true);
    CHECK(control<Yoga::InputTextField>("text")->text() == "Nuts");
    toggle("add_text", false);
    toggle("add_text", true);
    CHECK(control<Yoga::InputTextField>("text")->text() == "Nuts");
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: reopening uses the last values", "[plugin]")
{
    open(TEXT_SECTION, {{"add_text", true}, {"text", std::string{"Nuts"}}, {"size", 8.}});
    CHECK(block(1)->is_visible());
}

TEST_CASE_METHOD(PluginDialogFixture, "PluginDialog: dropdown without entries", "[plugin]")
{
    open(R"(
        {name='empty', type='combobox'},
        {name='on', type='bool'},
        {name='w', type='int', visible_if='on'}
    )");
    CHECK_FALSE(row("w")->is_visible());
    CHECK(std::get<std::string>(run().at("empty")).empty());
}
