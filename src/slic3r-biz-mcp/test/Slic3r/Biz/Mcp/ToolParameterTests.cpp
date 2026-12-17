#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/Mcp/ToolParameter.hpp"

using namespace Slic3r::Biz::Mcp;

namespace {

ToolParameters make_parameters()
{
    return ToolParameters{
        ToolParameter{
            .name         = "query",
            .description  = "Text to search for.",
            .value_schema = string_value(),
            .required     = true,
        },
        ToolParameter{
            .name          = "limit",
            .description   = "Maximum number of results.",
            .value_schema  = integer_value(1, 100),
            .default_value = 20,
        },
        ToolParameter{
            .name         = "scope",
            .description  = "Where to search.",
            .value_schema = enumeration_value({"print", "material"}),
        },
        ToolParameter{
            .name         = "position",
            .description  = "Position in millimeters.",
            .value_schema = array_value(number_value(0), 3, 3),
        },
        ToolParameter{
            .name         = "values",
            .description  = "Values by their names.",
            .value_schema = object_value(),
        },
    };
}

} // namespace

TEST_CASE("MCP input schema is built from the tool parameters", "[Mcp]")
{
    const nlohmann::json schema = build_input_schema(make_parameters());

    CHECK(schema["type"] == "object");
    CHECK(schema["additionalProperties"] == false);
    CHECK(schema["required"] == nlohmann::json::array({"query"}));
    CHECK(schema["properties"]["query"]["type"] == "string");
    CHECK(schema["properties"]["limit"]["type"] == "integer");
    CHECK(schema["properties"]["limit"]["default"] == 20);
    CHECK(schema["properties"]["limit"]["minimum"] == 1);
    CHECK(schema["properties"]["limit"]["maximum"] == 100);
    CHECK(schema["properties"]["scope"]["enum"] == nlohmann::json::array({"print", "material"}));
    CHECK(schema["properties"]["position"]["type"] == "array");
    CHECK(schema["properties"]["position"]["items"]["type"] == "number");
    CHECK(schema["properties"]["position"]["items"]["minimum"] == 0);
    CHECK(schema["properties"]["position"]["minItems"] == 3);
    CHECK(schema["properties"]["position"]["maxItems"] == 3);
    CHECK(schema["properties"]["values"]["type"] == "object");

    const nlohmann::json schema_without_parameters = build_input_schema(ToolParameters{});
    CHECK(
        schema_without_parameters
        == nlohmann::json{{"type", "object"}, {"additionalProperties", false}}
    );
}

TEST_CASE("MCP tool arguments are validated against the tool parameters", "[Mcp]")
{
    const ToolParameters parameters = make_parameters();

    SECTION("valid arguments get the default values")
    {
        const tl::expected<nlohmann::json, std::string> validated_arguments =
            validate_arguments(parameters, nlohmann::json{{"query", "infill"}});
        REQUIRE(validated_arguments.has_value());
        CHECK(*validated_arguments == nlohmann::json{{"query", "infill"}, {"limit", 20}});
    }

    SECTION("a missing required argument is refused")
    {
        CHECK_FALSE(validate_arguments(parameters, nlohmann::json::object()).has_value());
    }

    SECTION("an argument of a wrong type is refused")
    {
        CHECK_FALSE(validate_arguments(parameters, nlohmann::json{{"query", 5}}).has_value());
        CHECK_FALSE(
            validate_arguments(parameters, nlohmann::json{{"query", "infill"}, {"limit", 2.5}})
                .has_value()
        );
    }

    SECTION("a number out of range is refused")
    {
        CHECK_FALSE(
            validate_arguments(parameters, nlohmann::json{{"query", "infill"}, {"limit", 0}})
                .has_value()
        );
        CHECK_FALSE(
            validate_arguments(parameters, nlohmann::json{{"query", "infill"}, {"limit", 101}})
                .has_value()
        );
    }

    SECTION("a value that is not allowed is refused")
    {
        CHECK_FALSE(
            validate_arguments(
                parameters,
                nlohmann::json{{"query", "infill"}, {"scope", "printer"}}
            )
                .has_value()
        );
        CHECK(
            validate_arguments(parameters, nlohmann::json{{"query", "infill"}, {"scope", "print"}})
                .has_value()
        );
    }

    SECTION("an array is checked together with its items")
    {
        const nlohmann::json valid_position = nlohmann::json::array({1.5, 2, 0});
        CHECK(validate_arguments(
                  parameters,
                  nlohmann::json{{"query", "x"}, {"position", valid_position}}
        ).has_value());

        const nlohmann::json short_position = nlohmann::json::array({1.5, 2});
        CHECK_FALSE(
            validate_arguments(
                parameters,
                nlohmann::json{{"query", "x"}, {"position", short_position}}
            ).has_value()
        );

        const nlohmann::json negative_position = nlohmann::json::array({1.5, -2, 0});
        const tl::expected<nlohmann::json, std::string> validated_arguments = validate_arguments(
            parameters,
            nlohmann::json{{"query", "x"}, {"position", negative_position}}
        );
        REQUIRE_FALSE(validated_arguments.has_value());
        CHECK(validated_arguments.error().find("position[1]") != std::string::npos);
    }

    SECTION("an object may have any members")
    {
        const nlohmann::json values{{"layer_height", 0.2}, {"brim", true}};
        const tl::expected<nlohmann::json, std::string> validated_arguments =
            validate_arguments(parameters, nlohmann::json{{"query", "x"}, {"values", values}});
        REQUIRE(validated_arguments.has_value());
        CHECK((*validated_arguments)["values"] == values);

        CHECK_FALSE(
            validate_arguments(parameters, nlohmann::json{{"query", "x"}, {"values", "text"}})
                .has_value()
        );
    }

    SECTION("an unknown argument is refused")
    {
        CHECK_FALSE(
            validate_arguments(parameters, nlohmann::json{{"query", "infill"}, {"colour", "red"}})
                .has_value()
        );
    }
}
