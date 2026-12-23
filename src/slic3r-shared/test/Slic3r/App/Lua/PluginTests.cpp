#include "PluginTestUtils.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <string>

using Catch::Matchers::ContainsSubstring;

TEST_CASE("Plugin: param types of the dialog", "[plugin]")
{
    const std::string type =
        GENERATE(as<std::string>{}, "string", "float", "int", "bool", "combobox", "font");
    CAPTURE(type);
    const auto result = parse_plugin("{name='a', type='" + type + "'}");
    REQUIRE(result.has_value());
    CHECK(result->meta().params.front().type == type);
}

TEST_CASE("Plugin: unknown param type is rejected", "[plugin]")
{
    const auto mistyped = parse_plugin("{name='a', type='int'}, {name='b', type='combox'}");
    REQUIRE_FALSE(mistyped.has_value());
    CHECK_THAT(mistyped.error(), ContainsSubstring("'b'") && ContainsSubstring("'combox'"));

    const auto missing = parse_plugin("{name='b'}");
    REQUIRE_FALSE(missing.has_value());
    CHECK_THAT(missing.error(), ContainsSubstring("'b'"));
}

TEST_CASE("Plugin: print modes keep their own param types", "[plugin]")
{
    const auto result = parse_plugin("{name='w', type='double', default=1.5}", "print.print_mode");
    REQUIRE(result.has_value());
    CHECK(result->meta().params.front().type == "double");
}
