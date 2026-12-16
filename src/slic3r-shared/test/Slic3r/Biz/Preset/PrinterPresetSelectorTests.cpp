#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/Preset/PrinterPresetSelector.hpp"

#include <nlohmann/json.hpp>

namespace Slic3r::Biz::Preset {

TEST_CASE("PrinterPresetSelector::connect_materials reads type and color per slot", "[Connect]")
{
    const auto printer = nlohmann::json::parse(R"({
        "tools": {
            "0": { "material_package_instance": null },
            "1": { "material_package_instance": { "package": { "material": {
                "type": "PLA", "primary_color": { "color_rgba": "#008fbeff" } } } } },
            "2": { "material_package_instance": { "package": { "material": {
                "type": "PETG", "primary_color": { "color_rgba": "#194c55" } } } } },
            "3": { "material_package_instance": { "package": { "material": { "type": "ASA" } } } },
            "4": { "material_package_instance": { "package": { "material": {
                "type": "PLA", "primary_color": { "color_rgba": "not a color" } } } } },
            "1.2": { "material_package_instance": { "package": { "material": { "type": "TPU" } } } },
            "9": { "material_package_instance": { "package": { "material": { "type": "ABS" } } } }
        }
    })");

    const ConnectMaterials materials = PrinterPresetSelector::connect_materials(printer, 5);

    REQUIRE(materials.size() == 5);
    CHECK(materials[0].type.empty());
    CHECK(materials[0].color.empty());
    CHECK(materials[1].type == "PLA");
    CHECK(materials[1].color == "#008FBE");
    CHECK(materials[2].type == "PETG");
    CHECK(materials[2].color == "#194C55");
    CHECK(materials[3].type == "ASA");
    CHECK(materials[3].color.empty());
    CHECK(materials[4].type == "PLA");
    CHECK(materials[4].color.empty());

    const PreferredMaterialTypes types = PrinterPresetSelector::connect_material_types(printer, 5);
    CHECK(types == PreferredMaterialTypes{"", "PLA", "PETG", "ASA", "PLA"});
}

TEST_CASE("PrinterPresetSelector::connect_materials without tools", "[Connect]")
{
    const ConnectMaterials materials =
        PrinterPresetSelector::connect_materials(nlohmann::json::object(), 3);
    REQUIRE(materials.size() == 3);
    CHECK(materials[0].type.empty());
}

} // namespace Slic3r::Biz::Preset
