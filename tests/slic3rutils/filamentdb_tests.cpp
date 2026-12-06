// Copyright (c) 2026
// PrusaSlicer is released under the terms of the AGPLv3 or higher
//
// Tests for the FilamentDB sync helper logic. Currently focused on the
// `config_first_string` extractor — a regression target for the bug where
// commas embedded in `filament_vendor` (e.g. "Prusa Research, a.s.") were
// being interpreted as list separators and truncating the vendor before it
// reached the create payload.

#include <catch2/catch_test_macros.hpp>

#include <map>
#include <utility>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#include "slic3r/Utils/FilamentDB.hpp"

#include "libslic3r/AppConfig.hpp"
#include "libslic3r/Config.hpp"
#include "libslic3r/Preset.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/Utils.hpp"

using namespace Slic3r;
using filamentdb_detail::config_first_string;
using filamentdb_detail::extract_json_string;
using filamentdb_detail::bundle_to_candidates;

TEST_CASE("config_first_string: missing key returns empty", "[FilamentDB]")
{
    DynamicPrintConfig cfg;
    REQUIRE(config_first_string(cfg, "filament_vendor").empty());
    REQUIRE(config_first_string(cfg, "filament_type").empty());
}

TEST_CASE("config_first_string: coString preserves commas", "[FilamentDB]")
{
    // filament_vendor is coString — a single std::string. Embedded commas are
    // real data (e.g. legal entity suffixes) and must not be split.
    DynamicPrintConfig cfg;
    cfg.set_key_value("filament_vendor", new ConfigOptionString("Prusa Research, a.s."));

    REQUIRE(config_first_string(cfg, "filament_vendor") == "Prusa Research, a.s.");
}

TEST_CASE("config_first_string: coString preserves semicolons", "[FilamentDB]")
{
    DynamicPrintConfig cfg;
    cfg.set_key_value("filament_vendor", new ConfigOptionString("Vendor; Inc."));
    REQUIRE(config_first_string(cfg, "filament_vendor") == "Vendor; Inc.");
}

TEST_CASE("config_first_string: coString empty value yields empty string", "[FilamentDB]")
{
    DynamicPrintConfig cfg;
    cfg.set_key_value("filament_vendor", new ConfigOptionString(""));
    REQUIRE(config_first_string(cfg, "filament_vendor").empty());
}

TEST_CASE("config_first_string: coStrings returns first entry verbatim", "[FilamentDB]")
{
    // filament_type is coStrings — per-extruder. For a single filament preset
    // only [0] is set, but multi-extruder configs may stash multiple. We always
    // take values.front() and never split it.
    DynamicPrintConfig cfg;
    auto *opt = new ConfigOptionStrings();
    opt->values = { "PLA", "PETG" };
    cfg.set_key_value("filament_type", opt);

    REQUIRE(config_first_string(cfg, "filament_type") == "PLA");
}

TEST_CASE("config_first_string: coStrings empty vector yields empty string", "[FilamentDB]")
{
    DynamicPrintConfig cfg;
    cfg.set_key_value("filament_type", new ConfigOptionStrings());
    REQUIRE(config_first_string(cfg, "filament_type").empty());
}

TEST_CASE("config_first_string: coStrings preserves embedded commas in [0]", "[FilamentDB]")
{
    DynamicPrintConfig cfg;
    auto *opt = new ConfigOptionStrings();
    opt->values = { "PLA, modified" };
    cfg.set_key_value("filament_type", opt);

    REQUIRE(config_first_string(cfg, "filament_type") == "PLA, modified");
}

TEST_CASE("config_first_string: wrong type returns empty", "[FilamentDB]")
{
    // If a caller passes a key whose option is a non-string type, return empty
    // rather than serializing-and-truncating. Use a known-existing numeric key.
    DynamicPrintConfig cfg;
    cfg.set_key_value("filament_diameter", new ConfigOptionFloats({ 1.75 }));
    REQUIRE(config_first_string(cfg, "filament_diameter").empty());
}

// ---- parse_filamentdb_bundle (the INI parser used to ingest the
//      FilamentDB server's `/api/filaments/prusaslicer` response) ------------

TEST_CASE("parse_filamentdb_bundle: empty input yields no presets", "[FilamentDB]")
{
    REQUIRE(Slic3r::parse_filamentdb_bundle("").empty());
    REQUIRE(Slic3r::parse_filamentdb_bundle("\n\n#just a comment\n").empty());
}

TEST_CASE("parse_filamentdb_bundle: single section with key/value pairs", "[FilamentDB]")
{
    const std::string ini =
        "[filament:My PLA]\n"
        "filament_type = PLA\n"
        "filament_vendor = Acme\n"
        "temperature = 210\n";

    auto presets = Slic3r::parse_filamentdb_bundle(ini);
    REQUIRE(presets.size() == 1);
    CHECK(presets[0].name == "My PLA");
    CHECK(presets[0].type == "PLA");
    CHECK(presets[0].vendor == "Acme");
    REQUIRE(presets[0].config_pairs.size() == 3);
    // Order is preserved.
    CHECK(presets[0].config_pairs[0].first  == "filament_type");
    CHECK(presets[0].config_pairs[2].second == "210");
}

TEST_CASE("parse_filamentdb_bundle: multiple sections", "[FilamentDB]")
{
    const std::string ini =
        "[filament:A]\nfilament_type = PLA\n"
        "[filament:B]\nfilament_type = PETG\n";
    auto presets = Slic3r::parse_filamentdb_bundle(ini);
    REQUIRE(presets.size() == 2);
    CHECK(presets[0].name == "A");
    CHECK(presets[1].name == "B");
    CHECK(presets[1].type == "PETG");
}

TEST_CASE("parse_filamentdb_bundle: skips abstract presets", "[FilamentDB]")
{
    // PrusaSlicer convention: section names wrapped in '*…*' are inheritance
    // bases ("abstract") and should not appear as user-facing presets.
    const std::string ini =
        "[filament:*PLA*]\nfilament_type = PLA\n"  // dropped
        "[filament:Real PLA]\nfilament_vendor = Real\n";
    auto presets = Slic3r::parse_filamentdb_bundle(ini);
    REQUIRE(presets.size() == 1);
    CHECK(presets[0].name == "Real PLA");
}

TEST_CASE("parse_filamentdb_bundle: skips comments and blank lines", "[FilamentDB]")
{
    const std::string ini =
        "# Generated by FilamentDB\n"
        "\n"
        "[filament:Demo]\n"
        "# inline comment\n"
        "filament_type = PLA\n"
        "\n";
    auto presets = Slic3r::parse_filamentdb_bundle(ini);
    REQUIRE(presets.size() == 1);
    REQUIRE(presets[0].config_pairs.size() == 1);
    CHECK(presets[0].config_pairs[0].first == "filament_type");
}

TEST_CASE("parse_filamentdb_bundle: non-filament sections terminate tracking", "[FilamentDB]")
{
    // A section that doesn't start with "filament:" must reset the active
    // preset pointer so that any keys *after* it aren't mis-attributed.
    const std::string ini =
        "[filament:Real]\nfilament_type = PLA\n"
        "[print:My Print]\nlayer_height = 0.2\n"      // ignored
        "perimeter_extrusion_width = 0.45\n";          // also ignored (no active filament)
    auto presets = Slic3r::parse_filamentdb_bundle(ini);
    REQUIRE(presets.size() == 1);
    CHECK(presets[0].config_pairs.size() == 1);
    CHECK(presets[0].config_pairs[0].first == "filament_type");
}

TEST_CASE("parse_filamentdb_bundle: pre-section keys are ignored", "[FilamentDB]")
{
    // Keys that appear before any [filament:...] header have no current
    // preset to attach to and are silently dropped.
    const std::string ini =
        "filament_type = junk\n"
        "[filament:Good]\nfilament_type = PETG\n";
    auto presets = Slic3r::parse_filamentdb_bundle(ini);
    REQUIRE(presets.size() == 1);
    REQUIRE(presets[0].config_pairs.size() == 1);
    CHECK(presets[0].type == "PETG");
}

TEST_CASE("parse_filamentdb_bundle: trims whitespace around keys/values/names", "[FilamentDB]")
{
    const std::string ini =
        "[filament:   Spaced   ]\n"
        "  filament_vendor   =   Acme  \n";
    auto presets = Slic3r::parse_filamentdb_bundle(ini);
    REQUIRE(presets.size() == 1);
    CHECK(presets[0].name == "Spaced");
    REQUIRE(presets[0].config_pairs.size() == 1);
    CHECK(presets[0].config_pairs[0].first  == "filament_vendor");
    CHECK(presets[0].config_pairs[0].second == "Acme");
    CHECK(presets[0].vendor == "Acme");
}

TEST_CASE("parse_filamentdb_bundle: vendor with embedded comma survives", "[FilamentDB]")
{
    // Regression target: the parser must NOT split values on commas. This is
    // the same family of bug as the config_first_string corruption.
    const std::string ini =
        "[filament:Czech PLA]\n"
        "filament_vendor = Prusa Research, a.s.\n";
    auto presets = Slic3r::parse_filamentdb_bundle(ini);
    REQUIRE(presets.size() == 1);
    CHECK(presets[0].vendor == "Prusa Research, a.s.");
    REQUIRE(presets[0].config_pairs.size() == 1);
    CHECK(presets[0].config_pairs[0].second == "Prusa Research, a.s.");
}

TEST_CASE("parse_filamentdb_bundle: lines with no '=' are ignored within a section", "[FilamentDB]")
{
    const std::string ini =
        "[filament:Demo]\n"
        "garbage line without equals\n"
        "filament_type = PLA\n";
    auto presets = Slic3r::parse_filamentdb_bundle(ini);
    REQUIRE(presets.size() == 1);
    REQUIRE(presets[0].config_pairs.size() == 1);
    CHECK(presets[0].config_pairs[0].first == "filament_type");
}

// ---- extract_json_string (reads the #867 sync response fields:
//      matchedBy / matchedName / filamentId / error / sentName) --------------

TEST_CASE("extract_json_string: missing key returns empty", "[FilamentDB]")
{
    REQUIRE(extract_json_string("{\"a\":\"1\"}", "b").empty());
    REQUIRE(extract_json_string("", "a").empty());
}

TEST_CASE("extract_json_string: simple value", "[FilamentDB]")
{
    REQUIRE(extract_json_string("{\"matchedBy\":\"name\"}", "matchedBy") == "name");
}

TEST_CASE("extract_json_string: stops at the closing quote, ignores trailing keys", "[FilamentDB]")
{
    const std::string body = "{\"filamentId\":\"6630ab\",\"matchedName\":\"PLA Galaxy\"}";
    REQUIRE(extract_json_string(body, "filamentId") == "6630ab");
    REQUIRE(extract_json_string(body, "matchedName") == "PLA Galaxy");
}

TEST_CASE("extract_json_string: unescapes embedded quotes and backslashes", "[FilamentDB]")
{
    // value: She said "hi" \ done
    const std::string body = "{\"matchedName\":\"She said \\\"hi\\\" \\\\ done\"}";
    REQUIRE(extract_json_string(body, "matchedName") == "She said \"hi\" \\ done");
}

TEST_CASE("extract_json_string: unescapes \\n and \\t", "[FilamentDB]")
{
    REQUIRE(extract_json_string("{\"k\":\"a\\nb\\tc\"}", "k") == "a\nb\tc");
}

TEST_CASE("extract_json_string: null value yields empty", "[FilamentDB]")
{
    REQUIRE(extract_json_string("{\"matchedBy\":null}", "matchedBy").empty());
}

TEST_CASE("extract_json_string: numeric (non-string) value yields empty", "[FilamentDB]")
{
    REQUIRE(extract_json_string("{\"http\":409}", "http").empty());
}

TEST_CASE("extract_json_string: leading quote in search guards against suffix false-match", "[FilamentDB]")
{
    // Searching "name" must NOT match inside "matchedName" — the search includes
    // the opening quote ("name":), which only matches a key literally named name.
    const std::string body = "{\"matchedName\":\"X\"}";
    REQUIRE(extract_json_string(body, "name").empty());
}

TEST_CASE("extract_json_string: parses a realistic 409 name_id_mismatch body", "[FilamentDB]")
{
    const std::string body =
        "{\"error\":\"name_id_mismatch\","
        "\"message\":\"filamentdb_id resolves to ...\","
        "\"matchedBy\":\"id\",\"filamentId\":\"663012ab34cd\","
        "\"matchedName\":\"Fibreheart PPA\",\"sentName\":\"SirayaTech Fibreheart PPA\"}";
    CHECK(extract_json_string(body, "error")       == "name_id_mismatch");
    CHECK(extract_json_string(body, "filamentId")  == "663012ab34cd");
    CHECK(extract_json_string(body, "matchedName") == "Fibreheart PPA");
    CHECK(extract_json_string(body, "sentName")    == "SirayaTech Fibreheart PPA");
}

TEST_CASE("extract_json_string: tolerates whitespace around the colon", "[FilamentDB]")
{
    CHECK(extract_json_string("{\"error\": \"name_id_mismatch\"}", "error")  == "name_id_mismatch");
    CHECK(extract_json_string("{\"error\" : \"name_id_mismatch\"}", "error") == "name_id_mismatch");
    CHECK(extract_json_string("{\"error\"\n:\n  \"x\"}", "error")            == "x");
    // Pretty-printed multi-field body.
    const std::string pretty =
        "{\n  \"matchedBy\": \"id\",\n  \"filamentId\" : \"abc123\",\n  \"matchedName\": \"PLA\"\n}";
    CHECK(extract_json_string(pretty, "matchedBy")   == "id");
    CHECK(extract_json_string(pretty, "filamentId")  == "abc123");
    CHECK(extract_json_string(pretty, "matchedName") == "PLA");
}

// ---- bundle_to_candidates (turns the export INI bundle into "Link to existing"
//      choices — the #36 Phase 2 no-match flow) ------------------------------

TEST_CASE("bundle_to_candidates: empty bundle yields no candidates", "[FilamentDB]")
{
    REQUIRE(bundle_to_candidates("").empty());
    REQUIRE(bundle_to_candidates("[filament:No Id]\nfilament_type = PLA\n").empty());
}

TEST_CASE("bundle_to_candidates: extracts id/name/vendor/type", "[FilamentDB]")
{
    const std::string ini =
        "[filament:Galaxy PLA]\n"
        "filament_vendor = Acme\n"
        "filament_type = PLA\n"
        "filamentdb_id = 663012ab34cd\n";
    auto c = bundle_to_candidates(ini);
    REQUIRE(c.size() == 1);
    CHECK(c[0].id     == "663012ab34cd");
    CHECK(c[0].name   == "Galaxy PLA");
    CHECK(c[0].vendor == "Acme");
    CHECK(c[0].type   == "PLA");
}

TEST_CASE("bundle_to_candidates: sections without a filamentdb_id are skipped", "[FilamentDB]")
{
    const std::string ini =
        "[filament:Has Id]\nfilament_type = PLA\nfilamentdb_id = aaa111\n"
        "[filament:No Id]\nfilament_type = PETG\n";  // dropped — can't link without an id
    auto c = bundle_to_candidates(ini);
    REQUIRE(c.size() == 1);
    CHECK(c[0].name == "Has Id");
    CHECK(c[0].id   == "aaa111");
}

TEST_CASE("bundle_to_candidates: de-dupes by id, keeping the shortest (base) name", "[FilamentDB]")
{
    // A multi-nozzle export: three sections, one shared id. The base name is the
    // shortest; the per-nozzle suffixes only lengthen it.
    const std::string ini =
        "[filament:PA-CF 0.6 Diamondback]\nfilamentdb_id = deadbeef\n"
        "[filament:PA-CF]\nfilamentdb_id = deadbeef\n"
        "[filament:PA-CF 0.4 Brass HF]\nfilamentdb_id = deadbeef\n";
    auto c = bundle_to_candidates(ini);
    REQUIRE(c.size() == 1);
    CHECK(c[0].id   == "deadbeef");
    CHECK(c[0].name == "PA-CF");
}

TEST_CASE("bundle_to_candidates: distinct ids preserve first-seen order", "[FilamentDB]")
{
    const std::string ini =
        "[filament:Zeta]\nfilamentdb_id = id_z\n"
        "[filament:Alpha]\nfilamentdb_id = id_a\n";
    auto c = bundle_to_candidates(ini);
    REQUIRE(c.size() == 2);
    CHECK(c[0].name == "Zeta");   // bundle order preserved (server sorts by name)
    CHECK(c[1].name == "Alpha");
    CHECK(c[0].id   == "id_z");
    CHECK(c[1].id   == "id_a");
}

// ---------------------------------------------------------------------------
// apply_filament_calibration / apply_filament_calibrations
// ---------------------------------------------------------------------------

namespace {

FilamentCalibration calibration(double pa, double flow)
{
    FilamentCalibration cal;
    cal.found                = true;
    cal.pressure_advance     = pa;
    cal.max_volumetric_speed = flow;
    return cal;
}

double flow_of(const DynamicPrintConfig &cfg) { return cfg.option<ConfigOptionFloats>("filament_max_volumetric_speed")->get_at(0); }
std::string start_gcode_of(const DynamicPrintConfig &cfg) { return cfg.option<ConfigOptionStrings>("start_filament_gcode")->get_at(0); }

// A PresetBundle loaded from a temporary data folder: a printer with a 0.4 and a 0.6 nozzle, and
// user filament presets as Filament DB's bundle gives them for a filament calibrated for one
// nozzle only, without flow or pressure advance.
struct CalibrationFixture
{
    boost::filesystem::path dir;
    std::string             old_data_dir;
    AppConfig               app{AppConfig::EAppMode::Editor};
    PresetBundle            bundle;

    // What the source was asked, in order
    std::vector<std::pair<std::string, double>> asked;
    std::map<std::string, FilamentCalibration>  known;

    explicit CalibrationFixture(const std::string &first = "Matte Blue", const std::string &second = "Matte Yellow",
                                const std::string &printer_extra = "")
        : dir(boost::filesystem::temp_directory_path() / boost::filesystem::unique_path("fdbcal-%%%%-%%%%"))
        , old_data_dir(Slic3r::data_dir())
    {
        boost::filesystem::create_directories(dir);
        Slic3r::set_data_dir(dir.string());
        bundle.setup_directories();
        write(dir / "vendor" / "CalTest.ini", R"([vendor]
name = Cal Test
config_version = 0.0.1

[printer_model:CAL2T]
name = Cal 2T
variants = 0.4
technology = FFF
family = CAL

[printer:Cal 2T]
printer_technology = FFF
printer_model = CAL2T
printer_variant = 0.4
nozzle_diameter = 0.4,0.6
)" + printer_extra);
        for (const char *name : { "Matte Blue", "Matte Yellow", "Plain Grey" })
            write(dir / "filament" / (std::string(name) + ".ini"), "filament_type = PLA\nfilament_vendor = Acme\n");
        app.set("filamentdb_url", "");
        app.set_variant("CalTest", "CAL2T", "0.4", true);
        app.set("presets", "printer", "Cal 2T");
        app.set("presets", "filament", first);
        app.set("presets", "filament_1", second);
        bundle.load_presets(app, ForwardCompatibilitySubstitutionRule::EnableSystemSilent);
    }
    ~CalibrationFixture()
    {
        Slic3r::set_data_dir(old_data_dir);
        boost::system::error_code ec;
        boost::filesystem::remove_all(dir, ec);
    }

    static void write(const boost::filesystem::path &path, const std::string &text)
    {
        boost::nowide::ofstream f(path.string());
        f << text;
    }

    FilamentCalibrationSource source()
    {
        return [this](const std::string &name, double nozzle_diameter) {
            asked.emplace_back(name, nozzle_diameter);
            const auto it = known.find(name);
            return it == known.end() ? FilamentCalibration() : it->second;
        };
    }

    // The preset as the collection stores it, not the edited copy of the selected one
    const DynamicPrintConfig &stored(const std::string &name) { return bundle.filaments.find_preset(name, false, false)->config; }
    // The config the slicer prints an extruder's filament with
    const DynamicPrintConfig &printed(size_t extruder)
    {
        return bundle.filaments.find_preset(bundle.extruders_filaments[extruder].get_selected_preset_name())->config;
    }
};

} // namespace

TEST_CASE("apply_filament_calibration: sets the values the calibration has", "[FilamentDB]")
{
    DynamicPrintConfig cfg;
    cfg.set_key_value("filament_max_volumetric_speed", new ConfigOptionFloats({0.}));
    cfg.set_key_value("extrusion_multiplier", new ConfigOptionFloats({0.97}));
    cfg.set_key_value("filament_retract_length", new ConfigOptionFloatsNullable({0.8}));
    cfg.set_key_value("start_filament_gcode", new ConfigOptionStrings({"; Filament gcode\n"}));

    apply_filament_calibration(cfg, calibration(0.025, 30.), PACalibrationCommand::M572);

    CHECK(flow_of(cfg) == 30.);
    CHECK(start_gcode_of(cfg) == "; Filament gcode\nM572 S0.0250 ; FilamentDB pressure advance");
    // Not in the calibration: kept
    CHECK(cfg.option<ConfigOptionFloats>("extrusion_multiplier")->get_at(0) == 0.97);
    CHECK(cfg.option<ConfigOptionFloatsNullable>("filament_retract_length")->get_at(0) == 0.8);
}

TEST_CASE("apply_filament_calibration: retraction and extrusion multiplier", "[FilamentDB]")
{
    DynamicPrintConfig cfg;
    cfg.set_key_value("start_filament_gcode", new ConfigOptionStrings({"M572 S0.05"}));

    FilamentCalibration cal;
    cal.found                = true;
    cal.extrusion_multiplier = 0.98;
    cal.retract_length       = 0.6;
    cal.retract_speed        = 35.;
    cal.retract_lift         = 0.2;
    apply_filament_calibration(cfg, cal, PACalibrationCommand::M572);

    CHECK(cfg.option<ConfigOptionFloats>("extrusion_multiplier")->get_at(0) == 0.98);
    CHECK(cfg.option<ConfigOptionFloatsNullable>("filament_retract_length")->get_at(0) == 0.6);
    CHECK(cfg.option<ConfigOptionFloatsNullable>("filament_retract_speed")->get_at(0) == 35.);
    CHECK(cfg.option<ConfigOptionFloatsNullable>("filament_retract_lift")->get_at(0) == 0.2);
    // No flow and no pressure advance in the calibration
    CHECK_FALSE(cfg.has("filament_max_volumetric_speed"));
    CHECK(start_gcode_of(cfg) == "M572 S0.05");
}

TEST_CASE("apply_filament_calibrations: every extruder's filament, at its own nozzle", "[FilamentDB]")
{
    CalibrationFixture f;
    REQUIRE(f.bundle.extruders_filaments.size() == 2);
    REQUIRE(f.bundle.extruders_filaments[0].get_selected_preset_name() == "Matte Blue");
    REQUIRE(f.bundle.extruders_filaments[1].get_selected_preset_name() == "Matte Yellow");
    REQUIRE(flow_of(f.printed(1)) == 0.);

    f.known["Matte Blue"]   = calibration(0.025, 30.);
    f.known["Matte Yellow"] = calibration(0.031, 24.);
    const std::vector<std::string> calibrated = apply_filament_calibrations(f.bundle, f.source());

    CHECK(calibrated == std::vector<std::string>{"Matte Blue", "Matte Yellow"});
    CHECK(f.asked == std::vector<std::pair<std::string, double>>{{"Matte Blue", 0.4}, {"Matte Yellow", 0.6}});
    CHECK(flow_of(f.printed(0)) == 30.);
    CHECK(flow_of(f.printed(1)) == 24.);
    CHECK(start_gcode_of(f.printed(1)).find("S0.0310") != std::string::npos);
    // The Filament tab's preset: its stored and edited copies agree, so it isn't modified
    CHECK(flow_of(f.stored("Matte Blue")) == 30.);
    CHECK(flow_of(f.bundle.filaments.get_edited_preset().config) == 30.);
    CHECK_FALSE(f.bundle.filaments.current_is_dirty());
    // A preset no extruder has is left alone
    CHECK(flow_of(f.stored("Plain Grey")) == 0.);
}

TEST_CASE("apply_filament_calibrations: a filament without a calibration keeps its values", "[FilamentDB]")
{
    CalibrationFixture f("Plain Grey", "Matte Yellow");
    f.known["Matte Yellow"] = calibration(0.025, 30.);
    const std::string grey_gcode = start_gcode_of(f.printed(0));

    CHECK(apply_filament_calibrations(f.bundle, f.source()) == std::vector<std::string>{"Matte Yellow"});
    CHECK(flow_of(f.printed(0)) == 0.);
    CHECK(start_gcode_of(f.printed(0)) == grey_gcode);
    CHECK(flow_of(f.printed(1)) == 30.);
}

TEST_CASE("apply_filament_calibrations: only the given extruders", "[FilamentDB]")
{
    CalibrationFixture f;
    f.known["Matte Blue"]   = calibration(0.025, 30.);
    f.known["Matte Yellow"] = calibration(0.031, 24.);

    // An extruder the printer doesn't have is skipped
    CHECK(apply_filament_calibrations(f.bundle, f.source(), {1, 7, -1}) == std::vector<std::string>{"Matte Yellow"});
    CHECK(f.asked == std::vector<std::pair<std::string, double>>{{"Matte Yellow", 0.6}});
    CHECK(flow_of(f.printed(0)) == 0.);
    CHECK(flow_of(f.printed(1)) == 24.);
}

TEST_CASE("apply_filament_calibrations: a preset two extruders share is asked for once", "[FilamentDB]")
{
    CalibrationFixture f("Matte Blue", "Matte Blue");
    f.known["Matte Blue"] = calibration(0.025, 30.);

    CHECK(apply_filament_calibrations(f.bundle, f.source()) == std::vector<std::string>{"Matte Blue"});
    CHECK(f.asked == std::vector<std::pair<std::string, double>>{{"Matte Blue", 0.4}});
    CHECK(flow_of(f.printed(1)) == 30.);
}

TEST_CASE("apply_filament_calibrations: a shared preset keeps the first extruder's nozzle", "[FilamentDB]")
{
    CalibrationFixture f("Matte Blue", "Matte Blue");
    // Another calibration per nozzle
    const FilamentCalibrationSource by_nozzle = [&f](const std::string &name, double nozzle_diameter) {
        f.asked.emplace_back(name, nozzle_diameter);
        return nozzle_diameter == 0.4 ? calibration(0.025, 30.) : calibration(0.018, 45.);
    };

    // Asked for the second extruder alone, as when the preset is selected for it
    CHECK(apply_filament_calibrations(f.bundle, by_nozzle, {1}) == std::vector<std::string>{"Matte Blue"});
    CHECK(f.asked == std::vector<std::pair<std::string, double>>{{"Matte Blue", 0.4}});
    CHECK(flow_of(f.printed(0)) == 30.);

    // The same as for all extruders
    apply_filament_calibrations(f.bundle, by_nozzle);
    CHECK(f.asked.back() == std::pair<std::string, double>{"Matte Blue", 0.4});
    CHECK(flow_of(f.printed(0)) == 30.);
}

TEST_CASE("apply_filament_calibrations: stops asking a server that doesn't answer", "[FilamentDB]")
{
    CalibrationFixture f;
    f.known["Matte Blue"].unreachable = true;
    f.known["Matte Yellow"]           = calibration(0.031, 24.);

    CHECK(apply_filament_calibrations(f.bundle, f.source()).empty());
    CHECK(f.asked.size() == 1);
    CHECK(flow_of(f.printed(1)) == 0.);
}

TEST_CASE("apply_filament_calibrations: the pressure advance command is the printer's", "[FilamentDB]")
{
    CalibrationFixture f("Matte Blue", "Matte Yellow", "gcode_flavor = klipper\n");
    f.known["Matte Yellow"] = calibration(0.031, 24.);

    apply_filament_calibrations(f.bundle, f.source());
    CHECK(start_gcode_of(f.printed(1)).find("SET_PRESSURE_ADVANCE ADVANCE=0.0310") != std::string::npos);
}
