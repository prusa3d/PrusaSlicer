#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "Slic3r/Biz/Preset/IO/PresetSelectionState.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

using Catch::Matchers::ContainsSubstring;
using nlohmann::ordered_json;
using Slic3r::Biz::Preset::IO::BundlePaths;
using Slic3r::Biz::Preset::IO::load_last_selection_state;
using Slic3r::Biz::Preset::IO::PresetSelectionState;
using Slic3r::Biz::Preset::IO::save_last_selection_state;
using Slic3r::Domain::PrinterTechnology;
using Slic3r::Domain::Preset::FeatureValue;
using Slic3r::Domain::Preset::FeederType;
using Slic3r::Domain::Preset::HwFeederConfig;
using Slic3r::Domain::Preset::HwPrinterConfig;
using Slic3r::Domain::Preset::HwToolConfig;
using Slic3r::Domain::Preset::MaterialConfig;

namespace fs = boost::filesystem;

namespace {

/** The stored selection is kept in a folder, which does not exist yet, of a temporary one. */
struct StoredSelectionFixture
{
    fs::path stored_path() const
    {
        return temp.path() / "presets" / "preset-last-selection.json";
    }

    void write_stored(const std::string& content) const
    {
        fs::create_directories(stored_path().parent_path());
        boost::nowide::ofstream file{stored_path().string()};
        file << content;
    }

    ordered_json read_stored() const
    {
        boost::nowide::ifstream file{stored_path().string()};
        return ordered_json::parse(file);
    }

    Tests::TestTempDir temp;
    /// Only the path of the stored selection is set.
    const BundlePaths paths{.last_selection_path = stored_path().string()};
};

PresetSelectionState make_state()
{
    return PresetSelectionState{
        .hw_config =
            HwPrinterConfig{
                .id         = "config-id",
                .printer_id = "printer",
                .vendor_id  = "vendor",
                .name       = "Printer name",
                .short_name = "Printer name",
                .technology = PrinterTechnology::FFF,
                .model      = {"model0", "base_model0"},
                .tool_count = 2,
                .features   = {{"some", FeatureValue{10.0}}, {"other", FeatureValue{false}}},
                .tools =
                    {HwToolConfig{.id = "tool1id", .features = {{"f1", FeatureValue{"v1"}}}},
                     HwToolConfig{.id = "tool2id", .features = {{"f2", FeatureValue{"v2"}}}}},
                .feeders =
                    {{{1, 2},
                      HwFeederConfig{
                          .id         = {"feeder1id"},
                          .type       = FeederType::MMU,
                          .model      = {"model1", "base_model1"},
                          .slot_count = 3,
                          .features   = {{"my", FeatureValue{2.1}}},
                      }}},
                .materials =
                    {{{1, 0},
                      MaterialConfig{
                          .id       = "Generic PLA",
                          .type     = "PLA",
                          .features = {{"mat", FeatureValue{true}}},
                      }}},
            },
        .printer_id   = "printer-preset",
        .print_id     = "print-preset",
        .tool_ids     = {"tool-preset-1", "tool-preset-2"},
        .material_ids = {"material-preset-1", "", "material-preset-3"},
        .enabled_extruders = {true, false, true},
    };
}

} // namespace

TEST_CASE_METHOD(StoredSelectionFixture, "Last preset selection is stored and loaded", "[preset]")
{
    SECTION("Nothing stored yet")
    {
        const auto loaded = load_last_selection_state(paths);
        REQUIRE(loaded.has_value());
        CHECK_FALSE(loaded->has_value());
    }

    SECTION("Stored selection is loaded back")
    {
        const PresetSelectionState state = make_state();
        save_last_selection_state(paths, state);

        const auto loaded = load_last_selection_state(paths);
        INFO((loaded.has_value() ? "" : loaded.error()));
        REQUIRE(loaded.has_value());
        REQUIRE(loaded->has_value());

        const PresetSelectionState& result = loaded->value();
        CHECK(result.hw_config.has_same_values(state.hw_config));
        CHECK(result.hw_config.id == state.hw_config.id);
        CHECK(result.hw_config.name == state.hw_config.name);
        CHECK(result.hw_config.materials == state.hw_config.materials);
        CHECK(result.printer_id == state.printer_id);
        CHECK(result.print_id == state.print_id);
        CHECK(result.tool_ids == state.tool_ids);
        CHECK(result.material_ids == state.material_ids);
        CHECK(result.enabled_extruders == state.enabled_extruders);
    }

    SECTION("Selection stored without the enabled extruders is loaded")
    {
        save_last_selection_state(paths, make_state());
        ordered_json stored = read_stored();
        REQUIRE(stored.erase("enabled_extruders") == 1);
        write_stored(stored.dump());

        const auto loaded = load_last_selection_state(paths);
        INFO((loaded.has_value() ? "" : loaded.error()));
        REQUIRE(loaded.has_value());
        REQUIRE(loaded->has_value());
        CHECK(loaded->value().enabled_extruders.empty());
        CHECK(loaded->value().material_ids == make_state().material_ids);
    }

    SECTION("Storing replaces the previous selection and leaves no other file behind")
    {
        PresetSelectionState state = make_state();
        save_last_selection_state(paths, state);

        state.printer_id   = "another-printer-preset";
        state.material_ids = {"another-material-preset"};
        save_last_selection_state(paths, state);

        const auto loaded = load_last_selection_state(paths);
        REQUIRE(loaded.has_value());
        REQUIRE(loaded->has_value());
        CHECK(loaded->value().printer_id == "another-printer-preset");
        CHECK(loaded->value().material_ids == std::vector<std::string>{"another-material-preset"});

        // It is in its folder, which did not exist before.
        CHECK(fs::is_regular_file(stored_path()));
        const fs::path presets_dir = stored_path().parent_path();
        CHECK(std::distance(fs::directory_iterator{presets_dir}, fs::directory_iterator{}) == 1);
    }
}

TEST_CASE_METHOD(StoredSelectionFixture, "Invalid last preset selection is reported", "[preset]")
{
    save_last_selection_state(paths, make_state());
    ordered_json stored = read_stored();

    SECTION("Empty file")
    {
        write_stored("");
        const auto loaded = load_last_selection_state(paths);
        REQUIRE_FALSE(loaded.has_value());
        CHECK_THAT(loaded.error(), ContainsSubstring("Failed to parse"));
    }

    SECTION("Truncated file")
    {
        const std::string content = stored.dump(2);
        write_stored(content.substr(0, content.size() / 2));
        const auto loaded = load_last_selection_state(paths);
        REQUIRE_FALSE(loaded.has_value());
        CHECK_THAT(loaded.error(), ContainsSubstring("Failed to parse"));
    }

    SECTION("Root is not an object")
    {
        write_stored("[1, 2, 3]");
        const auto loaded = load_last_selection_state(paths);
        REQUIRE_FALSE(loaded.has_value());
        CHECK_THAT(loaded.error(), ContainsSubstring("Not an object"));
    }

    SECTION("Missing member")
    {
        const std::string key =
            GENERATE("hw_config", "printer_id", "print_id", "tool_ids", "material_ids");
        stored.erase(key);
        write_stored(stored.dump());
        const auto loaded = load_last_selection_state(paths);
        REQUIRE_FALSE(loaded.has_value());
        CHECK_THAT(loaded.error(), ContainsSubstring("'" + key + "' not present"));
    }

    SECTION("Member of a wrong type")
    {
        SECTION("printer_id") { stored["printer_id"] = 5; }
        SECTION("print_id") { stored["print_id"] = ordered_json::array(); }
        SECTION("tool_ids") { stored["tool_ids"] = "tool-preset"; }
        SECTION("material_ids") { stored["material_ids"] = ordered_json::array({"a", 1}); }
        SECTION("enabled_extruders") { stored["enabled_extruders"] = "all"; }
        write_stored(stored.dump());
        const auto loaded = load_last_selection_state(paths);
        REQUIRE_FALSE(loaded.has_value());
        CHECK_THAT(loaded.error(), ContainsSubstring("Invalid '"));
    }

    SECTION("Printer configuration rejected by its loader")
    {
        stored["hw_config"].erase("technology");
        write_stored(stored.dump());
        const auto loaded = load_last_selection_state(paths);
        REQUIRE_FALSE(loaded.has_value());
        CHECK_THAT(loaded.error(), ContainsSubstring("Invalid 'hw_config'"));
    }

    SECTION("Printer configuration whose nested item cannot be converted")
    {
        stored["hw_config"]["tools"]["1.2"]["feeder"]["type"] = "not-a-feeder-type";
        write_stored(stored.dump());
        const auto loaded = load_last_selection_state(paths);
        REQUIRE_FALSE(loaded.has_value());
        CHECK_THAT(loaded.error(), ContainsSubstring("Invalid 'hw_config'"));
    }
}
