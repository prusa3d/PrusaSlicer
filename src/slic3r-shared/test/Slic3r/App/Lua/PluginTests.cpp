#include "PluginTestUtils.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <string>
#include <vector>

using namespace Slic3r::App::Lua;
using Catch::Matchers::ContainsSubstring;

namespace {

PluginMeta parse_meta(const std::string& params)
{
    const auto result = parse_plugin(params);
    INFO((result.has_value() ? std::string{} : result.error()));
    REQUIRE(result.has_value());
    return result->meta();
}

std::vector<std::string> names(const PluginMeta& meta)
{
    std::vector<std::string> result;
    for (const auto& param : meta.params) {
        result.push_back(param.name);
    }
    return result;
}

struct InvalidParams
{
    std::string params;
    std::vector<std::string> error_parts;
};

} // namespace

TEST_CASE("Plugin: sections keep the written order", "[plugin]")
{
    const auto meta = parse_meta(R"(
        {name='a', type='int'},
        {type='section', label='S1', params={{name='b', type='int'}, {name='c', type='int'}}},
        {name='d', type='bool'},
        {type='section', label='S2', params={{name='e', type='int'}}}
    )");

    REQUIRE(names(meta) == std::vector<std::string>{"a", "b", "c", "d", "e"});
    REQUIRE(meta.sections.size() == 2);
    CHECK(meta.sections[0].label == "S1");
    CHECK(meta.sections[1].label == "S2");
    CHECK_FALSE(meta.params[0].section.has_value());
    CHECK(meta.params[1].section == 0);
    CHECK(meta.params[2].section == 0);
    CHECK_FALSE(meta.params[3].section.has_value());
    CHECK(meta.params[4].section == 1);
}

TEST_CASE("Plugin: invalid params are rejected", "[plugin]")
{
    const auto invalid = GENERATE(values<InvalidParams>({
        {"{type='section', params={}}", {"label"}},
        {"{type='section', label='S'}", {"'S'", "params"}},
        {"{type='section', label='Outer', params={{type='section', label='Inner', params={}}}}",
         {"'Inner'"}},
        {"{name='a', type='int'}, {type='section', label='S', params={{name='a', type='int'}}}",
         {"'a'"}},
        {"{name='w', type='int', visible_if=true}", {"'w'", "visible_if"}},
        {"{name='w', type='int', visible_if='a =='}", {"'w'", "visible_if"}},
        {"{name='on', type='bool', default=true}, {name='count', type='int'}, {name='w', type='int', visible_if='nope == 1'}",
         {"'w'", "nope"}},
        {"{name='on', type='bool', default=true}, {name='count', type='int'}, {name='w', type='int', visible_if='on or nope'}",
         {"nope"}},
        {"{name='on', type='bool', default=true}, {name='count', type='int'}, {name='w', type='int', visible_if='count'}",
         {"'w'"}},
        {"{name='on', type='bool', default=true}, {name='count', type='int'}, {name='w', type='int', visible_if='on and count'}",
         {"'w'"}},
        {"{name='on', type='bool', default=true}, {name='count', type='int'}, {name='w', type='int', visible_if='not count'}",
         {"'w'"}},
        {"{name='on', type='bool', default=true}, {name='count', type='int'}, {name='w', type='int', visible_if='foo(1)'}",
         {"'w'", "foo"}},
        {"{name='count', type='int'}, {type='section', label='S', visible_if='count', params={}}", {"'S'"}},
        {"{name='text', type='string'}, {name='w', type='int', visible_if='text =~ /(/'}",
         {"'w'", "visible_if"}},
        {"{name='text', type='string'}, {name='w', type='int', visible_if='text =~ /a/'}",
         {"'w'", "visible_if"}},
        {"{name='count', type='int'}, {name='w', type='int', visible_if='count == \"3\"'}", {"'w'"}},
        {"{name='on', type='bool'}, {name='w', type='int', visible_if='on == \"true\"'}", {"'w'"}},
    }));
    CAPTURE(invalid.params);

    const auto result = parse_plugin(invalid.params);
    REQUIRE_FALSE(result.has_value());
    for (const auto& part : invalid.error_parts) {
        CHECK_THAT(result.error(), ContainsSubstring(part));
    }
}
