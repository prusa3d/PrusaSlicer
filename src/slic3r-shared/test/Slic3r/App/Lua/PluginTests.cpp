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

struct InvalidParams
{
    std::string params;
    std::vector<std::string> error_parts;
};

} // namespace

TEST_CASE("Plugin: label width", "[plugin]")
{
    const auto meta = parse_meta(
        "{name='a', label='A', type='int', label_width=35}, {name='b', label='B', type='int'}"
    );
    CHECK(meta.params[0].label_width == 35.0);
    CHECK_FALSE(meta.params[1].label_width.has_value());
}

TEST_CASE("Plugin: invalid params are rejected", "[plugin]")
{
    const auto invalid = GENERATE(values<InvalidParams>({
        {"{name='w', label='W', type='int', label_width=0}", {"'w'", "label_width"}},
        {"{name='w', label='W', type='int', label_width=100}", {"'w'", "label_width"}},
        {"{name='w', label='W', type='int', label_width=-5}", {"'w'", "label_width"}},
        {"{name='w', label='W', type='int', label_width='35%'}", {"'w'", "label_width"}},
        {"{name='w', type='int', label_width=35}", {"'w'", "label_width"}},
    }));
    CAPTURE(invalid.params);

    const auto result = parse_plugin(invalid.params);
    REQUIRE_FALSE(result.has_value());
    for (const auto& part : invalid.error_parts) {
        CHECK_THAT(result.error(), ContainsSubstring(part));
    }
}
