#include "Slic3r/App/Preview/PreviewCameraGizmo.hpp"

#include <catch2/catch_test_macros.hpp>
#include "Slic3r/Biz/Preset/ProjectPresetView.hpp"

using namespace Slic3r::Biz::Preset;
using namespace Slic3r;

namespace {
Domain::Preset::HwPrinterConfig& add_hw_config(Domain::Preset::PrinterConfigs& dest, const std::string& id)
{
    dest[id] = Domain::Preset::HwPrinterConfig{.id=id, .tool_count = 1, .tools={{}}};
    return dest[id];
}

template <typename T>
struct IsStdPairWithSecondBool : std::false_type {};

template <typename T>
struct IsStdPairWithSecondBool<std::pair<T,bool>> : std::true_type {};

template<typename R>
std::vector<std::string> range_to_ids(R&& range)
{
    const auto id = []<typename T>(const T& item) -> const std::string&
    {
        if constexpr (IsStdPairWithSecondBool<T>::value) {
            return item.first.get().id;
        } else {
            return item.id;
        }
    };
    std::vector<std::string> ids;
    for (const auto& item : range) {
        ids.push_back(id(item));
    }
    return ids;
}

}

TEST_CASE("HwPrinterConfigProjectView", "[preset]")
{
    SECTION("Empty view")
    {
        Domain::Preset::Bundle bundle;
        RuntimePresets runtime;
        HwPrinterConfigProjectView view{bundle, runtime};
        REQUIRE(std::ranges::empty(view.items()) == true);
    }

    SECTION("Single in bundle")
    {
        Domain::Preset::Bundle bundle;
        RuntimePresets runtime;

        add_hw_config(bundle.printer_configs, "id1");

        HwPrinterConfigProjectView view{bundle, runtime};
        REQUIRE(range_to_ids(view.items()) == std::vector<std::string>{"id1"});
    }

    SECTION("Single in runtime")
    {
        Domain::Preset::Bundle bundle;
        RuntimePresets runtime;

        add_hw_config(runtime.printer_configs, "id1");

        HwPrinterConfigProjectView view{bundle, runtime};
        REQUIRE(range_to_ids(view.items()) == std::vector<std::string>{"id1"});
    }
    SECTION("One in both")
    {
        Domain::Preset::Bundle bundle;
        RuntimePresets runtime;

        add_hw_config(bundle.printer_configs, "id1");
        add_hw_config(runtime.printer_configs, "id2");

        HwPrinterConfigProjectView view{bundle, runtime};
        REQUIRE(range_to_ids(view.items()) == std::vector<std::string>{"id1", "id2"});
    }
}

TEST_CASE("PrinterPresetProjectView", "[preset]")
{
    SECTION("Empty view")
    {
        for (const bool preset_in_bundle : {true, false}) {
            INFO((preset_in_bundle ? "Testing preset in bundle" : "Testing preset in runtime"));
            Domain::Preset::Bundle bundle;
            RuntimePresets runtime;
            add_hw_config(preset_in_bundle ? bundle.printer_configs : runtime.printer_configs, "id1");
            PrinterPresetProjectView view{bundle, runtime, "id1"};
            REQUIRE(std::ranges::empty(view.items()) == true);
        }
    }

    SECTION("Single item view")
    {
        for (const bool preset_in_bundle : {true, false}) {
            INFO((preset_in_bundle ? "Testing preset in bundle" : "Testing preset in runtime"));
            Domain::Preset::Bundle bundle;
            RuntimePresets runtime;
            add_hw_config(preset_in_bundle ? bundle.printer_configs : runtime.printer_configs, "id1");

            if (preset_in_bundle)
                bundle.evaluated_presets["id1"] = std::vector{Domain::Preset::EvaluatedPrinterPreset{.preset = {.id = "id1"}}};
            else
                runtime.printer["id1"] = std::vector{Domain::Preset::EvaluatedPrinterPreset::Preset{.id = "id1"}};

            PrinterPresetProjectView view{bundle, runtime, "id1"};
            REQUIRE(range_to_ids(view.items()) == std::vector<std::string>{"id1"});
        }
    }
    SECTION("Two item view")
    {
        Domain::Preset::Bundle bundle;
        RuntimePresets runtime;
        add_hw_config(bundle.printer_configs, "id1");
        add_hw_config(runtime.printer_configs, "id2");

        bundle.evaluated_presets["id1"] = std::vector{Domain::Preset::EvaluatedPrinterPreset{.preset = {.id = "id1"}}};
        runtime.printer["id1"] = std::vector{Domain::Preset::EvaluatedPrinterPreset::Preset{.id = "id2"}};

        PrinterPresetProjectView view{bundle, runtime, "id1"};
        REQUIRE(range_to_ids(view.items()) == std::vector<std::string>{"id1", "id2"});

    }
}

TEST_CASE("PrintPresetProjectView", "[preset]")
{
    SECTION("Empty view")
    {
        Domain::Preset::Bundle bundle;
        RuntimePresets runtime;
        add_hw_config(bundle.printer_configs, "id1");


        PrintPresetProjectView view{bundle, runtime, "id1", "printer1"};
        REQUIRE(std::ranges::empty(view.items()) == true);
    }

    SECTION("Single item view")
    {
        for (const bool preset_in_bundle : {true, false}) {
            INFO((preset_in_bundle ? "Testing preset in bundle" : "Testing preset in runtime"));
            Domain::Preset::Bundle bundle;
            RuntimePresets runtime;
            add_hw_config(bundle.printer_configs, "id1");

            if (preset_in_bundle) {
                bundle.evaluated_presets["id1"] = std::vector{Domain::Preset::EvaluatedPrinterPreset{
                    .preset = {.id = "printer1"},
                    .prints = {Domain::Preset::EvaluatedPrintPreset{{.id = "print1"}, {}, {}}}
                }};
            } else {
                runtime.print[{"id1", "printer1"}] = std::vector{Domain::Preset::EvaluatedPrintPreset::Preset{.id="print1"}};
            }

            PrintPresetProjectView view{bundle, runtime, "id1", "printer1"};
            REQUIRE(range_to_ids(view.items()) == std::vector<std::string>{"print1"});
        }
    }

    SECTION("Two items view")
    {
        Domain::Preset::Bundle bundle;
        RuntimePresets runtime;
        add_hw_config(bundle.printer_configs, "id1");

        bundle.evaluated_presets["id1"] = std::vector{Domain::Preset::EvaluatedPrinterPreset{
            .preset = {.id = "printer1"},
            .prints = {Domain::Preset::EvaluatedPrintPreset{{.id = "print1"}, {}, {}}}
        }};
        runtime.print[{"id1", "printer1"}] = std::vector{Domain::Preset::EvaluatedPrintPreset::Preset{.id="print2"}};

        PrintPresetProjectView view{bundle, runtime, "id1", "printer1"};
        REQUIRE(range_to_ids(view.items()) == std::vector<std::string>{"print1", "print2"});
    }
}

TEST_CASE("ToolPrintPresetProjectView", "[preset]")
{
    SECTION("Empty view")
    {
        Domain::Preset::Bundle bundle;
        RuntimePresets runtime;
        add_hw_config(bundle.printer_configs, "id1");

        ToolPrintPresetProjectView view{bundle, runtime, "id1", "printer1", "print1", 0};
        REQUIRE(std::ranges::empty(view.items()) == true);
    }

    SECTION("Single item view")
    {
        for (const bool preset_in_bundle : {true, false}) {
            INFO((preset_in_bundle ? "Testing preset in bundle" : "Testing preset in runtime"));
            Domain::Preset::Bundle bundle;
            RuntimePresets runtime;
            const auto& hw_config = add_hw_config(bundle.printer_configs, "id1");

            bundle.evaluated_presets["id1"] = std::vector{Domain::Preset::EvaluatedPrinterPreset{
                .preset = {.id = "printer1"},
                .prints = {Domain::Preset::EvaluatedPrintPreset{{.id = "print1"}, {{}}, {}}}
            }};
            if (preset_in_bundle) {
                bundle.evaluated_presets["id1"].front().prints.front().tools.front().emplace_back(
                    Domain::Preset::EvaluatedToolPrintPreset::Preset{.id = "tool_print1"}
                );
            } else {
                runtime.add_tool_print({"id1", "printer1", "print1"}, hw_config, 0, {.id="tool_print1"});
            }

            ToolPrintPresetProjectView view{bundle, runtime, "id1", "printer1", "print1", 0};
            REQUIRE(range_to_ids(view.items()) == std::vector<std::string>{"tool_print1"});
        }
    }

    SECTION("Two items view")
    {
        Domain::Preset::Bundle bundle;
        RuntimePresets runtime;
        const auto& hw_config = add_hw_config(bundle.printer_configs, "id1");

        bundle.evaluated_presets["id1"] = std::vector{Domain::Preset::EvaluatedPrinterPreset{
            .preset = {.id = "printer1"},
            .prints = {Domain::Preset::EvaluatedPrintPreset{{.id = "print1"}, {{}}, {}}}
        }};
        bundle.evaluated_presets["id1"].front().prints.front().tools.front().emplace_back(
            Domain::Preset::EvaluatedToolPrintPreset::Preset{.id = "tool_print1"}
        );
        runtime.add_tool_print({"id1", "printer1", "print1"}, hw_config, 0, {.id="tool_print2"});

        ToolPrintPresetProjectView view{bundle, runtime, "id1", "printer1", "print1", 0};
        REQUIRE(range_to_ids(view.items()) == std::vector<std::string>{"tool_print1", "tool_print2"});
    }
}

TEST_CASE("MaterialPresetProjectView", "[preset]")
{
    SECTION("Empty view")
    {
        Domain::Preset::Bundle bundle;
        RuntimePresets runtime;
        add_hw_config(bundle.printer_configs, "id1");

        MaterialPresetProjectView view{bundle, runtime, "id1", "printer1", "print1", 0};
        REQUIRE(std::ranges::empty(view.items()) == true);
    }

    SECTION("Single item view")
    {
        for (const bool preset_in_bundle : {true, false}) {
            INFO((preset_in_bundle ? "Testing preset in bundle" : "Testing preset in runtime"));
            Domain::Preset::Bundle bundle;
            RuntimePresets runtime;
            const auto& hw_config = add_hw_config(bundle.printer_configs, "id1");

            bundle.evaluated_presets["id1"] = std::vector{Domain::Preset::EvaluatedPrinterPreset{
                .preset = {.id = "printer1"},
                .prints = {Domain::Preset::EvaluatedPrintPreset{{.id = "print1"}, {{}}, {{}}}}
            }};
            if (preset_in_bundle) {
                bundle.evaluated_presets["id1"].front().prints.front().materials.front().emplace_back(
                    Domain::Preset::EvaluatedMaterialPreset::Preset{.id = "material1"}, Domain::Preset::MatDbMatchRule{}
                );
            } else {
                runtime.add_material({"id1", "printer1", "print1"}, hw_config, 0, {.id="material1"});
            }

            MaterialPresetProjectView view{bundle, runtime, "id1", "printer1", "print1", 0};
            REQUIRE(range_to_ids(view.items()) == std::vector<std::string>{"material1"});
        }
    }

    SECTION("Two items view")
    {
        Domain::Preset::Bundle bundle;
        RuntimePresets runtime;
        const auto& hw_config = add_hw_config(bundle.printer_configs, "id1");

        bundle.evaluated_presets["id1"] = std::vector{Domain::Preset::EvaluatedPrinterPreset{
            .preset = {.id = "printer1"},
            .prints = {Domain::Preset::EvaluatedPrintPreset{{.id = "print1"}, {{}}, {{}}}}
        }};
        bundle.evaluated_presets["id1"].front().prints.front().materials.front().emplace_back(
            Domain::Preset::EvaluatedMaterialPreset::Preset{.id = "material1"},
            Domain::Preset::MatDbMatchRule{}
        );
        runtime.add_material({"id1", "printer1", "print1"}, hw_config, 0, {.id="material2"});

        MaterialPresetProjectView view{bundle, runtime, "id1", "printer1", "print1", 0};
        REQUIRE(range_to_ids(view.items()) == std::vector<std::string>{"material1", "material2"});
    }
}

TEST_CASE("PrintCoverageProjectView", "[preset]")
{
    using Domain::Preset::EvaluatedPrintPreset;
    using Domain::Preset::EvaluatedToolPrintPreset;

    Domain::Preset::Bundle bundle;
    RuntimePresets runtime;
    Domain::Preset::HwPrinterConfig& hw_config = add_hw_config(bundle.printer_configs, "id1");
    hw_config.tool_count                       = 2;
    hw_config.tools                            = {{}, {}};

    const auto print = [](const std::string& id, bool first_tool, bool second_tool)
    {
        EvaluatedPrintPreset result{{.id = id}, {{}, {}}, {}};
        if (first_tool) {
            result.tools[0].emplace_back(EvaluatedToolPrintPreset::Preset{.id = id + "-tool1"});
        }
        if (second_tool) {
            result.tools[1].emplace_back(EvaluatedToolPrintPreset::Preset{.id = id + "-tool2"});
        }
        return result;
    };
    auto& prints =
        bundle.evaluated_presets["id1"]
            .emplace_back(
                Domain::Preset::
                    EvaluatedPrinterPreset{.hw_config = hw_config, .preset = {.id = "printer1"}}
            )
            .prints;
    prints = {print("first", true, false), print("second", false, true)};
    const PrintCoverageProjectView view{bundle.evaluated_presets, runtime, hw_config, "printer1"};

    SECTION("A print preset covers the slots whose tool has a tool print preset")
    {
        CHECK(view.covers("first", {true, false}));
        CHECK(view.covers("first", {}));
        CHECK_FALSE(view.covers("first", {true, true}));
        CHECK_FALSE(view.covers("second", {}));
        CHECK(range_to_ids(view.items({false, true})) == std::vector<std::string>{"second"});
    }

    SECTION("Slots without a common print preset are not combinable")
    {
        CHECK_FALSE(view.has_common_print({true, true}));
        CHECK(view.combinable({true, true}, {}) == std::vector<bool>{true, false});
        CHECK(view.combinable({true, true}, "second") == std::vector<bool>{false, true});
        CHECK(view.combinable({true, true}, "unknown") == std::vector<bool>{true, false});
    }

    SECTION("Slots with a common print preset stay enabled")
    {
        prints.push_back(print("both", true, true));

        CHECK(view.has_common_print({true, true}));
        CHECK(range_to_ids(view.items({true, true})) == std::vector<std::string>{"both"});
        CHECK(view.combinable({true, true}, {}) == std::vector<bool>{true, true});
        CHECK(view.combinable({true, true}, "first") == std::vector<bool>{true, false});
    }

    SECTION("A slot with a print preset is picked when no enabled one has any")
    {
        prints = {print("second", false, true)};

        CHECK(view.combinable({true, false}, {}) == std::vector<bool>{false, true});
    }
}
