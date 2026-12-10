#include <catch2/catch_test_macros.hpp>
#include "Slic3r/Biz/Config/HwConfigJson.hpp" // IWYU pragma: keep
#include <iostream>
#include <magic_enum/magic_enum.hpp>
#include <nlohmann/json.hpp>

using nlohmann::ordered_json;
using Slic3r::Domain::PrinterTechnology;
using Slic3r::Domain::Preset::FeatureValue;
using Slic3r::Domain::Preset::FeederType;
using Slic3r::Domain::Preset::HwFeederConfig;
using Slic3r::Domain::Preset::MaterialConfig;
using Slic3r::Domain::Preset::HwPrinterConfig;
using Slic3r::Domain::Preset::HwToolConfig;
using Slic3r::Domain::Preset::HwToolConfigs;
using Slic3r::Biz::Config::load_hw_config;

TEST_CASE("HwPrinterConfig json roundtrip", "[HwPrinterConfigRoundtrip]")
{
    const HwPrinterConfig config{
        .id = "id",
        .printer_id = "printer",
        .vendor_id = "vendor",
        .name = "name",
        .technology = PrinterTechnology::FFF,
        .model = {"model0", "base_model0"},
        .tool_count = 3,
        .features =
            {
                {"some", FeatureValue{10.0}},
                {"other", FeatureValue{false}},
            },
        .tools =
            {HwToolConfig{.id = "tool1id", .features = {{"f1", FeatureValue{"v1"}}}},
             HwToolConfig{.id = "tool2id", .features = {{"f2", FeatureValue{"v2"}}}},
             HwToolConfig{.id = "tool3id", .features = {{"f3", FeatureValue{"v3"}}}}},
        .feeders =
            {{{1, 2},
              HwFeederConfig{
                  .id = {"feeder1id"},
                  .type = FeederType::MMU,
                  .model = {"model1", "base_model1"},
                  .slot_count = 3,
                  .features =
                      {
                          {"my", FeatureValue{2.1}},
                      },
              }},
             {{3, 4},
              HwFeederConfig{
                  .id = {"feeder2id"},
                  .type = FeederType::Manual,
                  .model = {"model2", "base_model2"},
                  .slot_count = 2,
                  .features =
                      {
                          {"theirs", FeatureValue{false}},
                      },
              }}},
        .materials = {
            {{5, 6},
             MaterialConfig{
                 .id="Generic PLA",
                 .type="PLA",
                 .features = {
                     {"mat", FeatureValue{true}},
                 },
             }}
        }
    };

    ordered_json json = config;
    const auto result{load_hw_config(json)};

    INFO((result.has_value() ? "" : result.error()));
    CHECK(result.has_value());
}

namespace {

/** A valid printer config with two tools ("0", "1"), a feeder ("1.2") and a material ("1.0"). */
ordered_json valid_config_json()
{
    const HwPrinterConfig config{
        .id         = "id",
        .printer_id = "printer",
        .vendor_id  = "vendor",
        .name       = "name",
        .technology = PrinterTechnology::FFF,
        .model      = {"model0", "base_model0"},
        .tool_count = 2,
        .tools      = {HwToolConfig{.id = "tool1id"}, HwToolConfig{.id = "tool2id"}},
        .feeders =
            {{{1, 2},
              HwFeederConfig{
                  .id         = {"feeder1id"},
                  .type       = FeederType::MMU,
                  .model      = {"model1", "base_model1"},
                  .slot_count = 3,
              }}},
        .materials = {{{1, 0}, MaterialConfig{.id = "Generic PLA", .type = "PLA"}}},
    };
    return config;
}

} // namespace

TEST_CASE("HwPrinterConfig json keeps the short name", "[config]")
{
    const auto loaded{load_hw_config(valid_config_json())};
    REQUIRE(loaded.has_value());
    HwPrinterConfig config = loaded.value();
    REQUIRE(config.name == "name");

    SECTION("Short name is set")
    {
        config.short_name = "short";
        const auto result{load_hw_config(ordered_json(config))};
        REQUIRE(result.has_value());
        CHECK(result->name == "name");
        CHECK(result->short_name == "short");
    }

    SECTION("Without a short name, the name is used")
    {
        config.short_name.clear();
        const auto result{load_hw_config(ordered_json(config))};
        REQUIRE(result.has_value());
        CHECK(result->short_name == "name");
    }
}

TEST_CASE("HwPrinterConfig json with invalid tools is rejected", "[config]")
{
    ordered_json json = valid_config_json();
    ordered_json& tools = json["tools"];
    REQUIRE(load_hw_config(json).has_value());

    SECTION("Tool address out of range")
    {
        tools["7"] = tools["1"];
        tools.erase("1");
    }

    SECTION("Zero tool address, when the addresses are counted from 1")
    {
        tools["00"] = tools["0"];
        tools.erase("0");
    }

    SECTION("Zero material address, when the addresses are counted from 1")
    {
        tools["2"] = tools["0"];
        tools.erase("0");
    }

    SECTION("Feeder of an unknown type")
    {
        tools["1.2"]["feeder"]["type"] = "unknown";
    }

    SECTION("Tool without an id")
    {
        tools["0"].erase("id");
    }

    const auto result{load_hw_config(json)};
    CHECK_FALSE(result.has_value());
}
