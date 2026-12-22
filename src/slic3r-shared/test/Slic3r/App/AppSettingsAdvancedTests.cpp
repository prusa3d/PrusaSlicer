#include <catch2/catch_test_macros.hpp>

#include <Slic3r/App/AppSettingsAdvanced.hpp>

#include <nlohmann/json.hpp>

using namespace Slic3r::App;

TEST_CASE("AppSettingsAdvanced: pinned dialogs JSON round trip")
{
    AppSettingsAdvanced settings;
    const Yoga::DialogGeometry geometry{10.f, 20.f, 300.f, 400.f, true};
    settings.set_dialog_geometry("TestDialog", geometry);

    const nlohmann::ordered_json json_value = settings;
    const AppSettingsAdvanced loaded        = json_value.get<AppSettingsAdvanced>();

    REQUIRE(loaded.dialog_geometry("TestDialog") == geometry);
    REQUIRE_FALSE(loaded.dialog_geometry("Other").has_value());
}

TEST_CASE("AppSettingsAdvanced: JSON without pinned dialogs still loads")
{
    const nlohmann::ordered_json json_value = {
        {"printer_favorite_presets", nlohmann::ordered_json::array()},
        {"material_favorite_presets", nlohmann::ordered_json::array()},
        {"recent_projects", nlohmann::ordered_json::array()}
    };

    AppSettingsAdvanced loaded;
    REQUIRE_NOTHROW(loaded = json_value.get<AppSettingsAdvanced>());
    REQUIRE(loaded.pinned_dialogs.empty());
}

TEST_CASE("AppSettingsAdvanced: per-printer material selections and colors round trip")
{
    AppSettingsAdvanced settings;
    settings.printer_material_selections["printer-id"] = {"pla-id", "petg-id"};
    settings.printer_material_colors["printer-id"] = {"#FF0000", "#00FF00"};

    const nlohmann::ordered_json json_value = settings;
    const AppSettingsAdvanced loaded        = json_value.get<AppSettingsAdvanced>();

    REQUIRE(loaded.printer_material_selections.at("printer-id")
        == std::vector<std::string>{"pla-id", "petg-id"});
    REQUIRE(loaded.printer_material_colors.at("printer-id")
        == std::vector<std::string>{"#FF0000", "#00FF00"});
}

TEST_CASE("AppSettingsAdvanced: legacy per-printer material selections migrate")
{
    AppSettingsAdvanced settings;
    nlohmann::ordered_json json_value = settings;
    json_value["printer_material_selections"] = {
        {"old-hw-config", {{"legacy-printer", {"pla", "petg"}},
                           {"current-printer", {"old-material"}}}},
        {"current-printer", {"new-material"}}
    };

    const auto loaded = json_value.get<AppSettingsAdvanced>();
    REQUIRE(loaded.printer_material_selections.at("legacy-printer")
        == std::vector<std::string>{"pla", "petg"});
    REQUIRE(loaded.printer_material_selections.at("current-printer")
        == std::vector<std::string>{"new-material"});
}

TEST_CASE("AppSettingsAdvanced: older JSON without printer material state still loads")
{
    const nlohmann::ordered_json json_value = {
        {"printer_favorite_presets", nlohmann::ordered_json::array()},
        {"material_favorite_presets", nlohmann::ordered_json::array()},
        {"recent_projects", nlohmann::ordered_json::array()}
    };

    const AppSettingsAdvanced loaded = json_value.get<AppSettingsAdvanced>();
    REQUIRE(loaded.printer_material_selections.empty());
    REQUIRE(loaded.printer_material_colors.empty());
}

TEST_CASE("AppSettingsAdvanced: invalid pinned dialogs are dropped")
{
    const nlohmann::ordered_json json_value = {
        {"printer_favorite_presets", nlohmann::ordered_json::array({"printer"})},
        {"material_favorite_presets", nlohmann::ordered_json::array()},
        {"recent_projects", nlohmann::ordered_json::array()},
        {"pinned_dialogs", {{"TestDialog", {{"left", nullptr}}}}}
    };

    AppSettingsAdvanced loaded;
    REQUIRE_NOTHROW(loaded = json_value.get<AppSettingsAdvanced>());
    REQUIRE(loaded.pinned_dialogs.empty());
    REQUIRE(loaded.printer_favorite_presets.contains("printer"));
}
