#include "Slic3r/App/Lua/PluginVisibility.hpp"

#include "PluginTestUtils.hpp"

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

using namespace Slic3r::App::Lua;

namespace {

PluginMeta parse_meta(const std::string& params)
{
    const auto result = parse_plugin(params);
    INFO((result.has_value() ? std::string{} : result.error()));
    REQUIRE(result.has_value());
    return result->meta();
}

std::vector<PluginBlockVisibility>
evaluate(const PluginMeta& meta, const PluginParamValueMap& values)
{
    return evaluate_visibility(meta, param_blocks(meta), values);
}

/// Visibility of param `w`, the last one of the last block.
bool shows_w(const PluginMeta& meta, const PluginParamValueMap& values)
{
    const auto blocks = evaluate(meta, values);
    return blocks.back().visible && blocks.back().params.back();
}

const std::string ALTERNATING_BLOCKS = R"(
    {name='on', type='bool'},
    {type='section', label='S1', visible_if='on', params={{name='a', type='int'}, {name='b', type='int'}}},
    {name='c', type='int'},
    {type='section', label='S2', params={{name='d', type='int'}}}
)";

} // namespace

TEST_CASE("Visibility: blocks follow the written order", "[plugin]")
{
    SECTION("sections between loose params")
    {
        const auto blocks = param_blocks(parse_meta(ALTERNATING_BLOCKS));
        REQUIRE(blocks.size() == 4);
        CHECK_FALSE(blocks[0].section.has_value());
        CHECK(blocks[1].section == 0);
        CHECK_FALSE(blocks[2].section.has_value());
        CHECK(blocks[3].section == 1);
        CHECK(blocks[1].params == std::vector<std::size_t>{1, 2});
        CHECK(blocks[3].params == std::vector<std::size_t>{4});
    }
    SECTION("section first")
    {
        const auto blocks = param_blocks(parse_meta(
            "{type='section', label='S', params={{name='a', type='int'}}}, {name='b', type='int'}"
        ));
        REQUIRE(blocks.size() == 2);
        CHECK(blocks[0].section == 0);
        CHECK_FALSE(blocks[1].section.has_value());
    }
}

TEST_CASE("Visibility: separators", "[plugin]")
{
    const auto meta = parse_meta(ALTERNATING_BLOCKS);

    SECTION("all blocks visible")
    {
        const auto blocks = evaluate(meta, {{"on", true}});
        REQUIRE(blocks.size() == 4);
        CHECK_FALSE(blocks[0].separator);
        CHECK(blocks[1].separator);
        CHECK(blocks[2].separator);
        CHECK(blocks[3].separator);
    }
    SECTION("hidden section between loose params")
    {
        const auto blocks = evaluate(meta, {{"on", false}});
        REQUIRE(blocks.size() == 4);
        CHECK(blocks[0].visible);
        CHECK_FALSE(blocks[1].visible);
        CHECK(blocks[2].visible);
        CHECK(blocks[3].visible);
        CHECK_FALSE(blocks[0].separator);
        CHECK_FALSE(blocks[1].separator);
        CHECK_FALSE(blocks[2].separator);
        CHECK(blocks[3].separator);
    }
}

TEST_CASE("Visibility: conditions", "[plugin]")
{
    SECTION("toggle")
    {
        const auto meta = parse_meta("{name='on', type='bool'}, {name='w', type='int', visible_if='on'}");
        CHECK(shows_w(meta, {{"on", true}}));
        CHECK_FALSE(shows_w(meta, {{"on", false}}));
    }
    SECTION("negated toggle")
    {
        const auto meta =
            parse_meta("{name='on', type='bool'}, {name='w', type='int', visible_if='not on'}");
        CHECK_FALSE(shows_w(meta, {{"on", true}}));
        CHECK(shows_w(meta, {{"on", false}}));
    }
    SECTION("dropdown")
    {
        const std::string shape =
            "{name='shape', type='combobox', allowed_values={'Round', 'Square'}},";
        const auto equal =
            parse_meta(shape + "{name='w', type='int', visible_if='shape == \"Square\"'}");
        CHECK(shows_w(equal, {{"shape", std::string{"Square"}}}));
        CHECK_FALSE(shows_w(equal, {{"shape", std::string{"Round"}}}));

        const auto different =
            parse_meta(shape + "{name='w', type='int', visible_if='shape != \"Square\"'}");
        CHECK_FALSE(shows_w(different, {{"shape", std::string{"Square"}}}));
        CHECK(shows_w(different, {{"shape", std::string{"Round"}}}));
    }
    SECTION("number")
    {
        const auto meta =
            parse_meta("{name='count', type='int'}, {name='w', type='int', visible_if='count > 2'}");
        CHECK_FALSE(shows_w(meta, {{"count", 2}}));
        CHECK(shows_w(meta, {{"count", 3}}));
        CHECK(shows_w(meta, {{"count", 2.5}}));
    }
    SECTION("name starting like a constant")
    {
        const auto meta = parse_meta(
            "{name='infill', type='int'}, {name='w', type='int', visible_if='infill > 2'}"
        );
        CHECK_FALSE(shows_w(meta, {{"infill", 2}}));
        CHECK(shows_w(meta, {{"infill", 3}}));
    }
    SECTION("font")
    {
        const auto meta = parse_meta(
            "{name='font', type='font'}, {name='w', type='int', visible_if='font == \"Arial\"'}"
        );
        Slic3r::Domain::FontDescriptor font{};
        font.name = "Arial";
        CHECK(shows_w(meta, {{"font", font}}));
        font.name = "Georgia";
        CHECK_FALSE(shows_w(meta, {{"font", font}}));
    }
    SECTION("section and field condition both have to hold")
    {
        const auto meta = parse_meta(R"(
            {name='x', type='bool'}, {name='y', type='bool'},
            {type='section', label='S', visible_if='x', params={{name='w', type='int', visible_if='y'}}}
        )");
        CHECK(shows_w(meta, {{"x", true}, {"y", true}}));
        CHECK_FALSE(shows_w(meta, {{"x", true}, {"y", false}}));
        CHECK_FALSE(shows_w(meta, {{"x", false}, {"y", true}}));
    }
    SECTION("section without a visible field is hidden")
    {
        const auto meta = parse_meta(R"(
            {name='on', type='bool'},
            {type='section', label='S', params={{name='w', type='int', visible_if='on'}}}
        )");
        CHECK_FALSE(evaluate(meta, {{"on", false}}).back().visible);
        CHECK(evaluate(meta, {{"on", true}}).back().visible);
    }
    SECTION("value of a hidden param counts")
    {
        const auto meta = parse_meta(R"(
            {name='x', type='bool'}, {name='y', type='bool', visible_if='x'},
            {name='w', type='int', visible_if='y'}
        )");
        CHECK(shows_w(meta, {{"x", false}, {"y", true}}));
    }
}

TEST_CASE("Visibility: dropdown entries with special characters", "[plugin]")
{
    const std::string size = R"({name='size', type='combobox', allowed_values={'Größe M', '3/4" pipe'}},)";
    const std::string umlaut{"Größe M"};
    const std::string quote{"3/4\" pipe"};

    const auto with_umlaut =
        parse_meta(size + R"({name='w', type='int', visible_if=[[size == "Größe M"]]})");
    CHECK(shows_w(with_umlaut, {{"size", umlaut}}));
    CHECK_FALSE(shows_w(with_umlaut, {{"size", quote}}));

    const auto with_quote =
        parse_meta(size + R"({name='w', type='int', visible_if=[[size == "3/4\" pipe"]]})");
    CHECK(shows_w(with_quote, {{"size", quote}}));
    CHECK_FALSE(shows_w(with_quote, {{"size", umlaut}}));
}
