#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Mcp/PresetToolGroup.hpp"
#include "Slic3r/App/Mcp/ToolGroupFixture.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"

using Slic3r::App::Mcp::PresetToolGroup;
using Slic3r::Biz::UndoSnapshotType;
using Slic3r::Domain::Preset::SelectedPreset;

namespace {

struct PresetToolGroupFixture : Slic3r::App::Mcp::Test::ToolGroupFixture
{
    PresetToolGroupFixture()
    {
        preset_tool_group.register_tools(tool_registry);
    }

    const SelectedPreset& selected_presets() const
    {
        return project_interactor.preset_interactor().selected_printer_preset();
    }

    std::string find_other_preset_id(const std::string& kind)
    {
        const nlohmann::json listed_presets =
            call_tool_for_json("list_presets", {{"kind", kind}})["presets"];
        for (const nlohmann::json& preset : listed_presets) {
            if (!preset["is_selected"].get<bool>()) {
                return preset["id"].get<std::string>();
            }
        }

        FAIL("The test presets have only one preset of the kind " << kind);
        return {};
    }

    /**
     * @brief Changes a value of the selected print preset, as the user does in the sidebar.
     */
    void change_print_preset_value()
    {
        const Slic3r::Domain::ConfigItem* perimeters =
            selected_presets().print.config_box().items.find("perimeters");
        REQUIRE(perimeters != nullptr);
        project_interactor.preset_interactor()
            .set_item_value(*perimeters, Slic3r::Domain::ConfigValue{perimeters->get<int>() + 1});
    }

    std::string find_printer_model_id(
        const std::string& technology,
        const bool is_selectable,
        const bool is_selected
    )
    {
        const nlohmann::json printer_models =
            call_tool_for_json("list_printer_models")["printer_models"];
        for (const nlohmann::json& printer_model : printer_models) {
            if (printer_model["technology"] == technology
                && printer_model["is_selectable"] == is_selectable
                && printer_model["is_selected"] == is_selected)
            {
                return printer_model["id"].get<std::string>();
            }
        }

        FAIL("The test presets have no such printer model");
        return {};
    }

    PresetToolGroup preset_tool_group{project_interactor};
};

} // namespace

TEST_CASE_METHOD(PresetToolGroupFixture, "MCP list_presets lists the presets of a kind", "[Mcp]")
{
    SECTION("exactly one print preset is the selected one")
    {
        const nlohmann::json listed_presets =
            call_tool_for_json("list_presets", {{"kind", "print"}})["presets"];

        std::size_t selected_preset_count = 0;
        for (const nlohmann::json& preset : listed_presets) {
            if (preset["is_selected"].get<bool>()) {
                ++selected_preset_count;
                CHECK(preset["id"] == selected_presets().print.id);
                CHECK(preset["name"] == selected_presets().print.name);
            }
        }

        CHECK(selected_preset_count == 1);
        CHECK(listed_presets.size() > 1);
    }

    SECTION("a kind or an index that the printer does not have is refused")
    {
        CHECK(call_tool("list_presets", {{"kind", "tool_print"}}).is_error);
        CHECK(call_tool("list_presets", {{"kind", "material"}, {"index", 7}}).is_error);
        CHECK(call_tool("list_presets", {{"kind", "printer_model"}}).is_error);
    }
}

TEST_CASE_METHOD(PresetToolGroupFixture, "MCP select_preset selects a preset by its id", "[Mcp]")
{
    SECTION("a print preset")
    {
        const std::string print_preset_id = find_other_preset_id("print");

        const nlohmann::json selected =
            call_tool_for_json("select_preset", {{"kind", "print"}, {"id", print_preset_id}});

        CHECK(selected["print_preset"]["id"] == print_preset_id);
        CHECK(selected_presets().print.id == print_preset_id);
        CHECK(selected["material_presets"].size() == selected_presets().materials.size());
        CHECK(undo_provider->snapshot_types.empty());
    }

    SECTION("the selected printer preset again changes nothing")
    {
        const std::string printer_preset_id = selected_presets().printer.id;
        change_print_preset_value();
        const int changed_perimeters =
            selected_presets().print.config_box().items.find("perimeters")->get<int>();

        call_tool_for_json("select_preset", {{"kind", "printer"}, {"id", printer_preset_id}});

        CHECK(
            selected_presets().print.config_box().items.find("perimeters")->get<int>()
            == changed_perimeters
        );
        CHECK(undo_provider->snapshot_types.empty());
    }

    SECTION("an unknown preset is refused")
    {
        const std::string print_preset_id = selected_presets().print.id;

        CHECK(call_tool("select_preset", {{"kind", "print"}, {"id", "no such preset"}}).is_error);
        CHECK(call_tool("select_preset", {{"kind", "printer"}, {"id", "no such preset"}}).is_error);
        CHECK(
            call_tool("select_preset", {{"kind", "material"}, {"id", "no such preset"}}).is_error
        );
        CHECK(
            call_tool(
                "select_preset",
                {{"kind", "material"},
                 {"id", selected_presets().materials.front().id},
                 {"index", 7}}
            )
                .is_error
        );
        CHECK(selected_presets().print.id == print_preset_id);
    }
}

TEST_CASE_METHOD(
    PresetToolGroupFixture,
    "MCP select_preset keeps changed values unless it is told to discard them",
    "[Mcp]"
)
{
    const std::string first_print_preset_id = selected_presets().print.id;
    const std::string other_print_preset_id = find_other_preset_id("print");
    change_print_preset_value();

    const Slic3r::Biz::Mcp::CallToolResult refusal =
        call_tool("select_preset", {{"kind", "print"}, {"id", other_print_preset_id}});
    CHECK(refusal.is_error);
    CHECK(text_of(refusal).find("changed_values set to discard") != std::string::npos);
    CHECK(text_of(refusal).find("or to transfer") != std::string::npos);
    CHECK(text_of(refusal).find("\"key\":\"perimeters\"") != std::string::npos);
    CHECK(selected_presets().print.id == first_print_preset_id);

    call_tool_for_json(
        "select_preset",
        {{"kind", "print"}, {"id", other_print_preset_id}, {"changed_values", "discard"}}
    );
    CHECK(selected_presets().print.id == other_print_preset_id);
}

TEST_CASE_METHOD(
    PresetToolGroupFixture,
    "MCP list_printer_models tells which models can be selected",
    "[Mcp]"
)
{
    const nlohmann::json printer_models =
        call_tool_for_json("list_printer_models")["printer_models"];

    std::size_t selected_model_count = 0;
    for (const nlohmann::json& printer_model : printer_models) {
        if (printer_model["is_selected"].get<bool>()) {
            ++selected_model_count;
            CHECK(printer_model["id"] == selected_presets().hw_config.id);
            CHECK(printer_model["is_selectable"] == true);
        }

        CHECK(printer_model.contains("reason") != printer_model["is_selectable"].get<bool>());
    }

    CHECK(selected_model_count == 1);
    // The test presets have a second nozzle of the same printer, printers without presets
    // and an SLA printer.
    CHECK_FALSE(find_printer_model_id("FFF", true, false).empty());
    CHECK_FALSE(find_printer_model_id("FFF", false, false).empty());
    CHECK_FALSE(find_printer_model_id("SLA", true, false).empty());

    CHECK(call_tool_for_json("list_printer_models", {{"search", "no model has this name"}})
              ["printer_models"]
                  .empty());
}

TEST_CASE_METHOD(
    PresetToolGroupFixture,
    "MCP select_printer_model switches the printer group to another model",
    "[Mcp]"
)
{
    const std::string first_model_id = selected_presets().hw_config.id;
    const std::string other_model_id = find_printer_model_id("FFF", true, false);

    SECTION("a model that can be selected")
    {
        const nlohmann::json selected_model =
            call_tool_for_json("select_printer_model", {{"id", other_model_id}});

        CHECK(selected_presets().hw_config.id == other_model_id);
        CHECK(selected_model["printer_model"]["id"] == other_model_id);
        CHECK(selected_model["print_preset"]["id"] == selected_presets().print.id);
        CHECK(
            undo_provider->snapshot_types
            == std::vector<UndoSnapshotType>{UndoSnapshotType::SelectPrinterPreset}
        );
        // The preset tools work with the presets of the new model.
        CHECK_FALSE(call_tool_for_json("list_presets", {{"kind", "print"}})["presets"].empty());
        CHECK(find_printer_model_id("FFF", true, true) == other_model_id);
    }

    SECTION("the selected model again changes nothing")
    {
        change_print_preset_value();
        const int changed_perimeters =
            selected_presets().print.config_box().items.find("perimeters")->get<int>();

        call_tool_for_json("select_printer_model", {{"id", first_model_id}});

        CHECK(
            selected_presets().print.config_box().items.find("perimeters")->get<int>()
            == changed_perimeters
        );
        CHECK(undo_provider->snapshot_types.empty());
    }

    SECTION("changed values are kept unless the call tells to discard them")
    {
        change_print_preset_value();

        const Slic3r::Biz::Mcp::CallToolResult refusal =
            call_tool("select_printer_model", {{"id", other_model_id}});
        CHECK(refusal.is_error);
        CHECK(text_of(refusal).find("changed_values set to discard") != std::string::npos);
        // The tool can not transfer the changed values to the presets of another model.
        CHECK(text_of(refusal).find("transfer") == std::string::npos);
        CHECK(text_of(refusal).find("\"key\":\"perimeters\"") != std::string::npos);
        CHECK(selected_presets().hw_config.id == first_model_id);

        call_tool_for_json(
            "select_printer_model",
            {{"id", other_model_id}, {"changed_values", "discard"}}
        );
        CHECK(selected_presets().hw_config.id == other_model_id);
    }

    SECTION("a model that can not be selected is refused")
    {
        const std::string model_without_presets = find_printer_model_id("FFF", false, false);

        CHECK(call_tool("select_printer_model", {{"id", "no such model"}}).is_error);
        CHECK(call_tool("select_printer_model", {{"id", model_without_presets}}).is_error);
        CHECK(selected_presets().hw_config.id == first_model_id);
        CHECK(undo_provider->snapshot_types.empty());
    }
}

TEST_CASE_METHOD(
    PresetToolGroupFixture,
    "MCP select_printer_model switches between an FDM and an SLA printer",
    "[Mcp]"
)
{
    const std::string fdm_model_id = selected_presets().hw_config.id;
    const std::string sla_model_id = find_printer_model_id("SLA", true, false);

    const nlohmann::json selected_model =
        call_tool_for_json("select_printer_model", {{"id", sla_model_id}});

    REQUIRE(selected_presets().technology() == Slic3r::Domain::PrinterTechnology::SLA);
    CHECK(selected_model["printer_model"]["id"] == sla_model_id);
    CHECK(selected_model["material_presets"].size() == 1);
    CHECK_FALSE(selected_model.contains("tool_print_presets"));
    CHECK(
        undo_provider->snapshot_types
        == std::vector<UndoSnapshotType>{UndoSnapshotType::SelectPrinterPreset}
    );

    SECTION("the preset tools work with the presets of the SLA printer")
    {
        CHECK_FALSE(call_tool_for_json("list_presets", {{"kind", "print"}})["presets"].empty());
        CHECK(call_tool("list_presets", {{"kind", "tool_print"}}).is_error);
        CHECK(call_tool("list_presets", {{"kind", "material"}, {"index", 1}}).is_error);

        const std::string material_preset_id = find_other_preset_id("material");
        const nlohmann::json selected =
            call_tool_for_json("select_preset", {{"kind", "material"}, {"id", material_preset_id}});

        CHECK(selected["material_presets"][0]["id"] == material_preset_id);
        CHECK(selected_presets().materials.front().id == material_preset_id);
    }

    SECTION("a changed value of the SLA printer is kept unless the call discards it")
    {
        const Slic3r::Domain::ConfigItem* exposure_time =
            selected_presets().materials.front().config_box().items.find("exposure_time");
        REQUIRE(exposure_time != nullptr);
        project_interactor.preset_interactor().set_item_value(
            *exposure_time,
            Slic3r::Domain::ConfigValue{exposure_time->get<double>() + 1.0}
        );

        const Slic3r::Biz::Mcp::CallToolResult refusal =
            call_tool("select_printer_model", {{"id", fdm_model_id}});
        CHECK(refusal.is_error);
        CHECK(text_of(refusal).find("\"key\":\"exposure_time\"") != std::string::npos);
        CHECK(text_of(refusal).find("\"kind\":\"material\"") != std::string::npos);
        CHECK(selected_presets().technology() == Slic3r::Domain::PrinterTechnology::SLA);

        call_tool_for_json(
            "select_printer_model",
            {{"id", fdm_model_id}, {"changed_values", "discard"}}
        );
        CHECK(selected_presets().technology() == Slic3r::Domain::PrinterTechnology::FFF);
        CHECK(selected_presets().hw_config.id == fdm_model_id);
    }
}

TEST_CASE_METHOD(
    PresetToolGroupFixture,
    "MCP select_preset transfers the changed values to the new presets",
    "[Mcp]"
)
{
    const std::string other_print_preset_id = find_other_preset_id("print");
    change_print_preset_value();
    const int changed_perimeters =
        selected_presets().print.config_box().items.find("perimeters")->get<int>();
    const Slic3r::Domain::ConfigItem* temperature =
        selected_presets().materials.front().config_box().items.find("temperature");
    REQUIRE(temperature != nullptr);
    const int changed_temperature = temperature->get<int>() + 7;
    project_interactor.preset_interactor()
        .set_item_value(*temperature, Slic3r::Domain::ConfigValue{changed_temperature});

    call_tool_for_json(
        "select_preset",
        {{"kind", "print"}, {"id", other_print_preset_id}, {"changed_values", "transfer"}}
    );

    CHECK(selected_presets().print.id == other_print_preset_id);
    CHECK(
        selected_presets().print.config_box().items.find("perimeters")->get<int>()
        == changed_perimeters
    );
    // The new print preset selects the material preset again, the value goes with it.
    CHECK(
        selected_presets().materials.front().config_box().items.find("temperature")->get<int>()
        == changed_temperature
    );

    // No answer stays behind in the interactor. A new project would not end with one.
    project_interactor.new_project();
    CHECK(workbench.projects().size() == 2);
}
