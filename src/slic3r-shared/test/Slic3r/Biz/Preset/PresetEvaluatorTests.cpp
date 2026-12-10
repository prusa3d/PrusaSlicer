#include <iostream>
#include <mutex>
#include <set>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "Slic3r/Biz/Preset/PresetEvaluator.hpp"
#include "Slic3r/Biz/Preset/IO/HwConfigLoader.hpp"
#include "Slic3r/Biz/Preset/IO/PresetLoader.hpp"
#include "Slic3r/Biz/Preset/IO/PresetSaver.hpp"
#include "Slic3r/Biz/Yaml/Yaml.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

namespace {

using namespace Slic3r::Domain::Preset;
using namespace Slic3r::Biz::Preset;

using PrintPreset = EvaluatedPrintPreset::Preset;

constexpr int USER_PERIMETERS = 7;

HwToolConfig make_tool(double nozzle_diameter, bool nozzle_high_flow)
{
    return {
        .id       = (nozzle_high_flow ? "hf-" : "std-") + std::to_string(nozzle_diameter),
        .features = {
            std::make_pair("nozzle_diameter", FeatureValue{nozzle_diameter}),
            std::make_pair("nozzle_high_flow", FeatureValue{nozzle_high_flow}),
        }
    };
}

HwPrinterConfig make_multi_tool_printer(HwToolConfigs tools)
{
    return {
        .technology = Slic3r::Domain::PrinterTechnology::FFF,
        .model      = {.model = "MT", .base_model = "MT"},
        .tool_count = static_cast<uint8_t>(tools.size()),
        .features   = {},
        .tools      = std::move(tools),
    };
}

// The presets of test/data/presets-extra/multi-tool, optionally with user presets added.
struct MultiToolPresets
{
    IO::PresetLoader loader;
    VendorInfo vendor_info;

    MultiToolPresets()
    {
        loader.load_dir(Tests::get_datadir().string() + "/presets-extra/multi-tool");
    }

    void load_user_preset(const std::string& path)
    {
        std::mutex mutex;
        loader.load(path, mutex, PresetOrigin::User);
    }

    PresetEvaluator::EvaluatedPrinterPresets evaluate(const HwPrinterConfig& hw_config) const
    {
        return PresetEvaluator{loader.presets(), vendor_info}.evaluate(hw_config);
    }
};

std::set<std::string> print_ids(const PresetEvaluator::EvaluatedPrinterPresets& printers)
{
    std::set<std::string> ids;
    for (const auto& printer : printers)
        for (const auto& print : printer.prints)
            ids.insert(print.preset.id);
    return ids;
}

const PrintPreset* find_print(
    const PresetEvaluator::EvaluatedPrinterPresets& printers,
    const std::function<bool(const PrintPreset&)>& pred
)
{
    for (const auto& printer : printers)
        for (const auto& print : printer.prints)
            if (pred(print.preset))
                return &print.preset;
    return nullptr;
}

const PrintPreset* find_print_by_id(
    const PresetEvaluator::EvaluatedPrinterPresets& printers,
    const std::string& id
)
{
    return find_print(printers, [&id](const PrintPreset& p) { return p.id == id; });
}

const PrintPreset* find_print_by_name(
    const PresetEvaluator::EvaluatedPrinterPresets& printers,
    const std::string& name
)
{
    return find_print(printers, [&name](const PrintPreset& p) { return p.name == name; });
}

// The node written to disk when the system preset is saved under a new name with a changed
// number of perimeters.
RootPresetNode user_preset_node(const PrintPreset& system, const std::string& name)
{
    PrintPreset user = system;
    user.features[IO::FEATURE_BASED_ID]      = system.id;
    user.features[IO::FEATURE_BASED_ROOT_ID] = system.root_id;
    user.id      = name + " id";
    user.root_id = name + " root id";
    user.origin  = PresetOrigin::User;
    user.name    = name;
    user.config_box().find("perimeters").item->set(USER_PERIMETERS);
    return IO::transform_for_saving(user, &system, {});
}

const std::string& saved_condition(const RootPresetNode& node)
{
    REQUIRE(node.variants.size() == 1);
    REQUIRE(node.variants.front().condition.has_value());
    return node.variants.front().condition.value().expr_str;
}

} // namespace

TEST_CASE("Preset Evaluator", "[preset]")
{
    using namespace Slic3r::Domain::Preset;
    using namespace Slic3r::Biz::Preset;
    using namespace Slic3r::Biz::Preset::IO;
    namespace Yaml = Slic3r::Biz::Yaml;

    PresetLoader loader;
    try {
        const std::string path = Tests::get_datadir().string()
            + "/presets/prusa-research-fff/PrusaResearch";
        loader.load_dir(path);

    } catch (const Yaml::ParseError& e) {
        std::cout << e.what() << std::endl;
        FAIL();
    }

    VendorInfo vendor_info;
    PresetEvaluator eval(loader.presets(), vendor_info);

    HwPrinterConfig hw_config = {
        .technology = Slic3r::Domain::PrinterTechnology::FFF,
        .model      = {.model = "COREONE", .base_model = "COREONE"},
        .tool_count = 1,
        .features   = {},
        .tools      = {
            {.features = {
                 std::make_pair("nozzle_diameter", FeatureValue{0.4}),
                 std::make_pair("nozzle_high_flow", FeatureValue{false}),
             }}
        }
    };

    auto printer_presets = eval.evaluate(hw_config);
    auto printer_preset  = printer_presets[0];
    // REQUIRE(printer_preset.preset.values.empty() == false);
    auto values = std::get<Slic3r::Domain::PrinterSettings>(printer_preset.preset.values);
    REQUIRE(values.find("single_extruder_multi_material").item->value().get<bool>() == false);

    REQUIRE(printer_preset.prints.empty() == false);

    for (const auto& print_preset : printer_preset.prints) {
        REQUIRE(print_preset.tools.size() == hw_config.tool_count);
        REQUIRE(print_preset.materials.empty() == false);
        for (const auto& tool : print_preset.tools) {
            REQUIRE(tool.empty() == false);
        }
    }
}

TEST_CASE("Material cache produces same results as uncached evaluation", "[preset]")
{
    using namespace Slic3r::Domain::Preset;
    using namespace Slic3r::Biz::Preset;
    using namespace Slic3r::Biz::Preset::IO;
    namespace Yaml = Slic3r::Biz::Yaml;

    PresetLoader loader;
    try {
        const std::string path = Tests::get_datadir().string()
            + "/presets/prusa-research-fff/PrusaResearch";
        loader.load_dir(path);
    } catch (const Yaml::ParseError& e) {
        std::cout << e.what() << std::endl;
        FAIL();
    }

    VendorInfo vendor_info;
    PresetEvaluator eval(loader.presets(), vendor_info);

    // Multi-tool config where all tools share the same id/features.
    // This exercises the material cache — tools after the first reuse cached results.
    HwToolConfig tool_04 = {
        .id = "0.4",
        .features = {
            std::make_pair("nozzle_diameter", FeatureValue{0.4}),
            std::make_pair("nozzle_high_flow", FeatureValue{false}),
        }
    };

    HwPrinterConfig hw_config = {
        .technology = Slic3r::Domain::PrinterTechnology::FFF,
        .model      = {.model = "COREONE", .base_model = "COREONE"},
        .tool_count = 3,
        .features   = {},
        .tools      = {tool_04, tool_04, tool_04},
    };

    auto cached   = eval.evaluate(hw_config, /*use_material_cache=*/true);
    auto uncached = eval.evaluate(hw_config, /*use_material_cache=*/false);

    REQUIRE(cached.size() == uncached.size());

    for (size_t p = 0; p < cached.size(); ++p) {
        const auto& cp = cached[p];
        const auto& up = uncached[p];

        REQUIRE(cp.preset.has_same_values(up.preset));
        REQUIRE(cp.prints.size() == up.prints.size());

        for (size_t pr = 0; pr < cp.prints.size(); ++pr) {
            const auto& c_print = cp.prints[pr];
            const auto& u_print = uncached[p].prints[pr];

            REQUIRE(c_print.preset.has_same_values(u_print.preset));
            REQUIRE(c_print.tools.size() == u_print.tools.size());
            REQUIRE(c_print.materials.size() == u_print.materials.size());

            for (size_t t = 0; t < c_print.tools.size(); ++t) {
                REQUIRE(c_print.tools[t].size() == u_print.tools[t].size());
                for (size_t i = 0; i < c_print.tools[t].size(); ++i) {
                    REQUIRE(c_print.tools[t][i].preset.has_same_values(
                        u_print.tools[t][i].preset));
                }
            }

            for (size_t t = 0; t < c_print.materials.size(); ++t) {
                REQUIRE(c_print.materials[t].size() == u_print.materials[t].size());
                for (size_t i = 0; i < c_print.materials[t].size(); ++i) {
                    REQUIRE(c_print.materials[t][i].preset.has_same_values(
                        u_print.materials[t][i].preset));
                }
            }
        }
    }
}

TEST_CASE("Print preset is kept when only some tools have a tool print preset", "[preset]")
{
    using namespace Slic3r::Domain::Preset;
    using namespace Slic3r::Biz::Preset;
    using namespace Slic3r::Biz::Preset::IO;

    PresetLoader loader;
    loader.load_dir(Tests::get_datadir().string() + "/presets/prusa-research-fff/PrusaResearch");

    VendorInfo vendor_info;
    PresetEvaluator eval(loader.presets(), vendor_info);

    const auto tool = [](const std::string& id, double diameter)
    {
        return HwToolConfig{
            .id       = id,
            .features = {
                std::make_pair("nozzle_diameter", FeatureValue{diameter}),
                std::make_pair("nozzle_high_flow", FeatureValue{false}),
            }
        };
    };
    const HwPrinterConfig hw_config = {
        .technology = Slic3r::Domain::PrinterTechnology::FFF,
        .model      = {.model = "COREONE", .base_model = "COREONE"},
        .tool_count = 2,
        .features   = {},
        .tools      = {tool("0.25", 0.25), tool("0.8", 0.8)},
    };

    const auto printers = eval.evaluate(hw_config);

    REQUIRE_FALSE(printers.empty());
    for (const auto& printer : printers) {
        REQUIRE_FALSE(printer.prints.empty());
        for (const auto& print : printer.prints) {
            REQUIRE(print.tools.size() == 2);
            CHECK_FALSE(print.tools[0].empty());
            CHECK(print.tools[1].empty());
        }
    }
}

TEST_CASE("Preset Eval feature propagation", "[preset]")
{
    using namespace Slic3r::Domain::Preset;
    using namespace Slic3r::Biz::Preset;
    using namespace Slic3r::Biz::Preset::IO;
    namespace Yaml = Slic3r::Biz::Yaml;

    PresetLoader loader;
    HwConfigLoader cfg_loader;
    VendorData vendor_data;
    try {
        const std::string path = Tests::get_datadir().string() + "/presets-extra/feature-prop";
        loader.load_dir(path);
        vendor_data = cfg_loader.load(path + "/vendor.yaml");
    } catch (const Yaml::ParseError& e) {
        std::cout << e.what() << std::endl;
        FAIL();
    }


    PresetEvaluator eval(loader.presets(), vendor_data.info);
    HwPrinterConfig hw_config = {
        .technology = Slic3r::Domain::PrinterTechnology::FFF,
        .model      = {.model = "COREONE", .base_model = "COREONE"},
        .tool_count = 1,
        .features   = {},
        .tools      = {
                {.features = {
                    std::make_pair("nozzle_diameter", FeatureValue{0.4}),
                    std::make_pair("nozzle_high_flow", FeatureValue{false}),
                }}
        }
    };

    auto printer_presets = eval.evaluate(hw_config);
    REQUIRE(printer_presets.size() == 2);

    //  printer_no_feat
    //      print_no_feat: filament_no_req, filament_forb_printer_feat, filament_forb_print_feat
    //  printer_with_feat
    //      print_feat: filament_no_req, filament_req_printer_feat, filament_req_print_feat
    struct ExpectedResultKey
    {
        const std::string_view printer;
        const std::string_view print;

        bool operator<(const ExpectedResultKey& rhs) const
        {
            return printer < rhs.printer || (printer == rhs.printer && print < rhs.print);
        }
    };

    struct ExpectedResult
    {
        std::vector<std::string_view> materials;
    };

    std::map<ExpectedResultKey, ExpectedResult> expected_results = {
        {ExpectedResultKey{"printer_no_feat", "print_no_feat"},
         ExpectedResult{
             {"filament_no_req", "filament_forb_printer_feat", "filament_forb_print_feat"}
         }},
        {ExpectedResultKey{"printer_with_feat", "print_feat"},
         ExpectedResult{
             {"filament_no_req", "filament_req_printer_feat", "filament_req_print_feat"}
         }},
        {ExpectedResultKey{"printer_with_feat", "print_no_feat"},
         ExpectedResult{
             {"filament_no_req", "filament_req_printer_feat", "filament_forb_print_feat"}
         }}
    };
    for (const auto& printer : printer_presets) {
        for (const auto& print : printer.prints) {
            auto it = expected_results.find({printer.preset.id, print.preset.id});
            INFO("Printer: "  << printer.preset.id << " Print: " << print.preset.id);
            REQUIRE(it != expected_results.end());
            for (const auto& exp_mat_id : it->second.materials) {
                INFO(exp_mat_id);
                REQUIRE(
                    std::ranges::any_of(
                        print.materials.at(0),
                        [&exp_mat_id](const auto& mat) { return mat.preset.id == exp_mat_id; }
                    )
                );
            }
        }
    }
}

TEST_CASE("Bare tool variable in a print preset means the first tool", "[preset]")
{
    const MultiToolPresets presets;

    SECTION("0.4 high flow first")
    {
        const auto ids = print_ids(
            presets.evaluate(make_multi_tool_printer({make_tool(0.4, true), make_tool(0.3, false)}))
        );
        CHECK(ids.contains("bare_hf_04"));
        CHECK_FALSE(ids.contains("bare_hf_06"));
        CHECK_FALSE(ids.contains("bare_std_03"));
        CHECK_FALSE(ids.contains("bare_std_04"));
    }

    SECTION("0.3 first")
    {
        const auto ids = print_ids(
            presets.evaluate(make_multi_tool_printer({make_tool(0.3, false), make_tool(0.4, true)}))
        );
        CHECK(ids.contains("bare_std_03"));
        CHECK_FALSE(ids.contains("bare_std_04"));
        CHECK_FALSE(ids.contains("bare_hf_04"));
        CHECK_FALSE(ids.contains("bare_hf_06"));
    }
}

TEST_CASE("any_tool in a print preset asks every tool of the printer", "[preset]")
{
    const MultiToolPresets presets;

    const auto tools = GENERATE(
        HwToolConfigs{make_tool(0.4, true), make_tool(0.3, false)},
        HwToolConfigs{make_tool(0.3, false), make_tool(0.4, true)}
    );
    const auto ids = print_ids(presets.evaluate(make_multi_tool_printer(tools)));

    // One preset per installed nozzle, whichever tool carries it.
    CHECK(ids.contains("any_hf_04"));
    CHECK(ids.contains("any_std_03"));
    // "Some tool is not high flow" and "some tool is 0.4" are true, but not for one tool.
    CHECK_FALSE(ids.contains("any_std_04"));
    CHECK_FALSE(ids.contains("any_hf_06"));
}

TEST_CASE("User print preset saved on a printer with different tools is offered again", "[preset]")
{
    const std::string system_id = GENERATE("bare_hf_04", "any_hf_04", "any_std_03");
    const std::string user_name = "My preset";
    INFO("Saved from: " << system_id);

    const auto printer = make_multi_tool_printer({make_tool(0.4, true), make_tool(0.3, false)});

    const MultiToolPresets presets;
    const auto evaluated = presets.evaluate(printer);
    const PrintPreset* system = find_print_by_id(evaluated, system_id);
    REQUIRE(system != nullptr);

    const RootPresetNode node = user_preset_node(*system, user_name);
    const std::string condition = saved_condition(node);
    INFO("Saved condition: " << condition);
    // A condition that can never be true is written as the constant false.
    CHECK(condition != Slic3r::Domain::Expr::to_string(Slic3r::Domain::Expr::ExprAst{false}));

    const Tests::TestTempDir dir;
    const std::string path = (dir.path() / "print-user.yaml").string();
    IO::save_transformed_preset_as_user(node, path);

    MultiToolPresets reloaded;
    reloaded.load_user_preset(path);

    const auto on_same_printer = reloaded.evaluate(printer);
    const PrintPreset* user = find_print_by_name(on_same_printer, user_name);
    REQUIRE(user != nullptr);
    CHECK(user->origin == PresetOrigin::User);
    CHECK(user->config_box().find("perimeters").item->get<int>() == USER_PERIMETERS);
    // The values that were not changed come from the system preset.
    CHECK(user->config_box().find("layer_height").item->get<double>()
          == system->config_box().find("layer_height").item->get<double>());

    // The condition still tells printers apart.
    const auto on_other_printer = reloaded.evaluate(make_multi_tool_printer({make_tool(0.6, true)}));
    CHECK(find_print_by_name(on_other_printer, user_name) == nullptr);
}

TEST_CASE("User print preset saved on a one-tool printer keeps its condition text", "[preset]")
{
    const MultiToolPresets presets;
    const auto evaluated = presets.evaluate(make_multi_tool_printer({make_tool(0.4, true)}));
    const PrintPreset* system = find_print_by_id(evaluated, "bare_hf_04");
    REQUIRE(system != nullptr);

    CHECK(
        saved_condition(user_preset_node(*system, "My preset"))
        == R"((((tool.nozzle_diameter == 0.4) and tool.nozzle_high_flow) and (printer.model == "MT")))"
    );
}
