#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Mcp/ConfigToolGroup.hpp"
#include "Slic3r/App/Mcp/ToolGroupFixture.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Domain/Percentage.hpp"

using Slic3r::App::Mcp::ConfigToolGroup;
using Slic3r::Domain::ConfigItem;

namespace {

struct ConfigToolGroupFixture : Slic3r::App::Mcp::Test::ToolGroupFixture
{
    ConfigToolGroupFixture()
    {
        config_tool_group.register_tools(tool_registry);
    }

    const ConfigItem& print_item(const std::string& key) const
    {
        const ConfigItem* item =
            project_interactor.preset_interactor()
                .selected_printer_preset()
                .print.config_box()
                .items.find(key);
        REQUIRE(item != nullptr);
        return *item;
    }

    nlohmann::json get_option(const std::string& key)
    {
        return call_tool_for_json("get_config", {{"keys", {key}}})["options"][0];
    }

    nlohmann::json search_options(const std::string& query)
    {
        return call_tool_for_json("search_options", {{"query", query}})["options"];
    }

    static bool has_option_key(const nlohmann::json& options, const std::string& key)
    {
        for (const nlohmann::json& option : options) {
            if (option.at("key") == key) {
                return true;
            }
        }

        return false;
    }

    ConfigToolGroup config_tool_group{project_interactor};
};

} // namespace

TEST_CASE_METHOD(ConfigToolGroupFixture, "MCP search_options finds options by words", "[Mcp]")
{
    SECTION("an option whose key holds the words comes first")
    {
        const nlohmann::json found_options =
            call_tool_for_json("search_options", {{"query", "perimeters"}});

        REQUIRE_FALSE(found_options["options"].empty());
        CHECK(
            found_options["options"][0]["key"].get<std::string>().find("perimeters")
            != std::string::npos
        );
        CHECK(found_options["total_option_count"] >= found_options["options"].size());
    }

    SECTION("a query without a match or without a word")
    {
        CHECK(call_tool_for_json("search_options", {{"query", "xyzzy"}})["options"].empty());
        CHECK(call_tool("search_options", {{"query", "  "}}).is_error);
    }
}

TEST_CASE_METHOD(ConfigToolGroupFixture, "MCP get_config reads the values of options", "[Mcp]")
{
    SECTION("a material option has a value for each material slot")
    {
        const nlohmann::json temperature = get_option("temperature");

        CHECK(temperature["location"] == "material");
        CHECK(temperature["material_values"].size() == 1);
        CHECK(temperature["material_values"][0].is_number_integer());
    }

    SECTION("an option that is not in a preset is refused")
    {
        CHECK(call_tool("get_config", {{"keys", {"no_such_option"}}}).is_error);
        CHECK(call_tool("get_config", {{"keys", {"extruder"}}}).is_error);
    }
}

TEST_CASE_METHOD(ConfigToolGroupFixture, "MCP set_config changes the values of options", "[Mcp]")
{
    SECTION("values of several kinds are written")
    {
        const int new_perimeters = print_item("perimeters").get<int>() + 2;
        const nlohmann::json fill_density{{"value", 37.5}, {"is_percent", true}};

        const nlohmann::json written_config = call_tool_for_json(
            "set_config",
            {{"values",
              {{"perimeters", new_perimeters},
               {"fill_density", fill_density},
               {"fill_pattern", "gyroid"},
               {"temperature", 222}}}}
        );

        CHECK(written_config["changed_keys"].size() == 4);
        CHECK(print_item("perimeters").get<int>() == new_perimeters);
        CHECK(print_item("fill_density").get<Slic3r::Domain::Percentage>().value == 37.5);
        CHECK(get_option("fill_density")["value"] == fill_density);
        CHECK(get_option("fill_pattern")["value"] == "gyroid");
        CHECK(get_option("temperature")["material_values"][0] == 222);
        CHECK(undo_provider->snapshot_types.empty());
    }

    SECTION("a value that is already set is reported as unchanged")
    {
        const int perimeters = print_item("perimeters").get<int>();

        const nlohmann::json written_config =
            call_tool_for_json("set_config", {{"values", {{"perimeters", perimeters}}}});

        CHECK(written_config["changed_keys"].empty());
        CHECK(written_config["unchanged_keys"] == nlohmann::json::array({"perimeters"}));
    }

    SECTION("no value is written when one of them is wrong")
    {
        const int perimeters              = print_item("perimeters").get<int>();
        const nlohmann::json wrong_values = nlohmann::json::array({
            nlohmann::json{{"perimeters", perimeters + 1}, {"fill_pattern", "no such pattern"}},
            nlohmann::json{{"perimeters", perimeters + 1}, {"no_such_option", 1}},
            nlohmann::json{{"perimeters", -1}},
            nlohmann::json{{"perimeters", "three"}},
            nlohmann::json{{"perimeters", 2.5}},
            nlohmann::json{{"perimeters", 5000000000}},
            nlohmann::json{{"fill_density", {{"value", 150}, {"is_percent", true}}}},
            nlohmann::json{{"extruder", 1}},
        });

        for (const nlohmann::json& values : wrong_values) {
            INFO(values.dump());
            CHECK(call_tool("set_config", {{"values", values}}).is_error);
        }

        CHECK(print_item("perimeters").get<int>() == perimeters);
    }

    SECTION("a tool or a material slot that the printer does not have is refused")
    {
        const nlohmann::json values{{"temperature", 222}};

        CHECK(call_tool("set_config", {{"values", values}, {"material_slots", {3}}}).is_error);
        CHECK(call_tool("set_config", {{"values", values}, {"tools", {0}}}).is_error);
        CHECK_FALSE(
            call_tool("set_config", {{"values", values}, {"material_slots", {0}}}).is_error
        );
    }
}

TEST_CASE_METHOD(
    ConfigToolGroupFixture,
    "MCP config tools work with the options of an SLA printer",
    "[Mcp]"
)
{
    select_sla_printer();

    SECTION("search_options finds the options of an SLA printer only")
    {
        CHECK(has_option_key(search_options("exposure_time"), "exposure_time"));
        CHECK_FALSE(has_option_key(search_options("perimeters"), "perimeters"));
    }

    SECTION("a material option and a print option are read and written")
    {
        const double exposure_time =
            get_option("exposure_time")["material_values"][0].get<double>();
        const bool supports_enable = get_option("supports_enable")["value"].get<bool>();

        const nlohmann::json written_config = call_tool_for_json(
            "set_config",
            {{"values",
              {{"exposure_time", exposure_time + 1.0}, {"supports_enable", !supports_enable}}}}
        );

        CHECK(written_config["changed_keys"].size() == 2);
        CHECK(get_option("exposure_time")["location"] == "material");
        CHECK(get_option("exposure_time")["material_values"][0] == exposure_time + 1.0);
        CHECK(get_option("supports_enable")["location"] == "print");
        CHECK(get_option("supports_enable")["value"] == !supports_enable);
    }

    SECTION("an option of an FDM printer and a tool are refused")
    {
        CHECK(call_tool("get_config", {{"keys", {"perimeters"}}}).is_error);
        CHECK(call_tool("set_config", {{"values", {{"perimeters", 3}}}}).is_error);
        CHECK(call_tool("set_config", {{"values", {{"supports_enable", true}}}, {"tools", {0}}})
                  .is_error);
    }
}
