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

TEST_CASE("Plugin: slider range", "[plugin]")
{
    SECTION("float")
    {
        const auto meta = parse_meta("{name='w', type='float', min=0.8, max=2.0, step=0.1}");
        REQUIRE(meta.params[0].range.has_value());
        CHECK(meta.params[0].range->min == 0.8);
        CHECK(meta.params[0].range->max == 2.0);
        CHECK(meta.params[0].range->step == 0.1);
        CHECK(meta.params[0].range->unit.empty());
        CHECK_FALSE(meta.params[0].range->show_range);
    }
    SECTION("unit and visible range")
    {
        const auto meta = parse_meta(
            "{name='w', type='float', min=0.8, max=2.0, step=0.1, unit='mm', show_range=true}"
        );
        REQUIRE(meta.params[0].range.has_value());
        CHECK(meta.params[0].range->unit == "mm");
        CHECK(meta.params[0].range->show_range);
    }
    SECTION("int has a default step")
    {
        const auto meta = parse_meta("{name='w', type='int', min=-1, max=1}");
        REQUIRE(meta.params[0].range.has_value());
        CHECK(meta.params[0].range->min == -1);
        CHECK(meta.params[0].range->step == 1);
    }
}

TEST_CASE("Plugin: invalid params are rejected", "[plugin]")
{
    const auto invalid = GENERATE(values<InvalidParams>({
        {"{name='w', type='float', min=1, step=1}", {"'w'", "max"}},
        {"{name='w', type='float', max=1, step=1}", {"'w'", "min"}},
        {"{name='w', type='float', min='1', max=2, step=1}", {"'w'", "min"}},
        {"{name='w', type='float', min=2, max=2, step=1}", {"'w'"}},
        {"{name='w', type='float', min=0, max=1, step=0}", {"'w'", "step"}},
        {"{name='w', type='float', min=0, max=1, step=-1}", {"'w'", "step"}},
        {"{name='w', type='float', min=0, max=1}", {"'w'", "step"}},
        {"{name='w', type='float', min=0, max=1, step=0.3}", {"'w'", "step"}},
        {"{name='w', type='float', min=0, max=1, step=0.5, default=3}", {"'w'", "default"}},
        {"{name='w', type='int', min=0, max=3, step=1.5}", {"'w'"}},
        {"{name='w', type='float', step=1}", {"'w'"}},
        {"{name='w', type='float', unit='mm'}", {"'w'", "unit"}},
        {"{name='w', type='float', show_range=true}", {"'w'", "show_range"}},
        {"{name='w', type='float', min=0, max=1, step=1, show_range='yes'}", {"'w'", "show_range"}},
        {"{name='w', type='string', min=0, max=1}", {"'w'"}},
        {"{name='w', type='int', min=0, max=4294967295}", {"'w'", "max"}},
        {"{name='w', type='float', min=0, max=0.000001, step=0.0000001}", {"'w'", "step"}},
        {"{name='w', type='float', min=0, max=10000, step=0.000001}", {"'w'", "step"}},
    }));
    CAPTURE(invalid.params);

    const auto result = parse_plugin(invalid.params);
    REQUIRE_FALSE(result.has_value());
    for (const auto& part : invalid.error_parts) {
        CHECK_THAT(result.error(), ContainsSubstring(part));
    }
}
