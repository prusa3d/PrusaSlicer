#include "Slic3r/Domain/Preset/SelectedPreset.hpp"
#include <catch2/catch_test_macros.hpp>

using namespace Slic3r::Domain;
using namespace Slic3r::Domain::Preset;

namespace {

EvaluatedPresetMetadata preset_metadata(const std::string& id)
{
    return {.root_id = id + "_root", .id = id, .name = id + " name"};
}

void check_metadata(const EvaluatedPresetMetadata& actual, const EvaluatedPresetMetadata& expected)
{
    CHECK(actual.root_id == expected.root_id);
    CHECK(actual.id == expected.id);
    CHECK(actual.name == expected.name);
}

} // namespace

TEST_CASE("SelectedPreset::make keeps the metadata of each preset", "[SelectedPreset]")
{
    SECTION("SLA")
    {
        const SelectedPresetMetadata metadata{
            .hw_config = HwPrinterConfig{.technology = PrinterTechnology::SLA, .tool_count = 1},
            .printer   = preset_metadata("printer"),
            .print     = preset_metadata("print"),
            .materials = {preset_metadata("material")},
        };

        const SelectedPreset selected = SelectedPreset::make(metadata, ConfigPackSLA{});

        REQUIRE(selected.technology() == PrinterTechnology::SLA);
        check_metadata(selected.printer.metadata(), metadata.printer);
        check_metadata(selected.print.metadata(), metadata.print);
        REQUIRE(selected.materials.size() == 1);
        check_metadata(selected.materials.front().metadata(), metadata.materials.front());
        CHECK(selected.tools.empty());

        const SelectedPresetMetadata roundtrip = selected.metadata();
        check_metadata(roundtrip.print, metadata.print);
    }

    SECTION("FFF")
    {
        const SelectedPresetMetadata metadata{
            .hw_config = HwPrinterConfig{.technology = PrinterTechnology::FFF, .tool_count = 1, .tools = {{}}},
            .printer   = preset_metadata("printer"),
            .print     = preset_metadata("print"),
            .tools     = {preset_metadata("tool")},
            .materials = {preset_metadata("material")},
        };

        const SelectedPreset selected = SelectedPreset::make(metadata, ConfigPackFDM{1});

        REQUIRE(selected.technology() == PrinterTechnology::FFF);
        check_metadata(selected.printer.metadata(), metadata.printer);
        check_metadata(selected.print.metadata(), metadata.print);
        REQUIRE(selected.tools.size() == 1);
        check_metadata(selected.tools.front().metadata(), metadata.tools.front());
        REQUIRE(selected.materials.size() == 1);
        check_metadata(selected.materials.front().metadata(), metadata.materials.front());
    }
}

TEST_CASE("SelectedPreset keeps at least one extruder enabled", "[SelectedPreset]")
{
    SelectedPreset selected;

    SECTION("only the first extruder is enabled by default")
    {
        CHECK(selected.is_extruder_enabled(0));
        CHECK_FALSE(selected.is_extruder_enabled(1));
    }

    SECTION("the first extruder can be disabled when another one is enabled")
    {
        selected.enabled_extruders = {false, true};

        CHECK_FALSE(selected.is_extruder_enabled(0));
        CHECK(selected.is_extruder_enabled(1));
        CHECK_FALSE(selected.is_extruder_enabled(2));
    }

    SECTION("added extruders are disabled")
    {
        selected.enabled_extruders = {false, true};
        selected.resize_enabled_extruders(3);

        CHECK(selected.enabled_extruders == std::vector<bool>{false, true, false});
    }

    SECTION("removing every enabled extruder falls back to the first one")
    {
        selected.enabled_extruders = {false, true};
        selected.resize_enabled_extruders(1);

        CHECK(selected.enabled_extruders.empty());
        CHECK(selected.is_extruder_enabled(0));
    }
}

TEST_CASE("Tool with a feeder is enabled when any of its slots is", "[SelectedPreset]")
{
    SelectedPreset selected;
    selected.hw_config.tool_count              = 1;
    selected.hw_config.tools                   = {{}};
    selected.hw_config.feeders[{0}].slot_count = 3;

    selected.enabled_extruders = {false, true, false};

    CHECK_FALSE(selected.is_extruder_enabled(0));
    CHECK(selected.is_tool_enabled(0));
}

TEST_CASE("SelectedPreset::make keeps the enabled extruders", "[SelectedPreset]")
{
    SelectedPresetMetadata metadata{
        .hw_config =
            HwPrinterConfig{
                .technology = PrinterTechnology::FFF,
                .tool_count = 2,
                .tools      = {{}, {}}
            },
        .printer   = preset_metadata("printer"),
        .print     = preset_metadata("print"),
        .tools     = {preset_metadata("tool_1"), preset_metadata("tool_2")},
        .materials = {preset_metadata("material_1"), preset_metadata("material_2")},
    };

    SECTION("stored ones are restored")
    {
        metadata.enabled_extruders = {false, true};

        const SelectedPreset selected = SelectedPreset::make(metadata, ConfigPackFDM{2});

        CHECK(selected.enabled_extruders == metadata.enabled_extruders);
        CHECK(selected.metadata().enabled_extruders == metadata.enabled_extruders);
    }

    SECTION("none enabled falls back to the first one")
    {
        metadata.enabled_extruders = {false, false};

        const SelectedPreset selected = SelectedPreset::make(metadata, ConfigPackFDM{2});

        CHECK(selected.is_extruder_enabled(0));
        CHECK_FALSE(selected.is_extruder_enabled(1));
    }
}
