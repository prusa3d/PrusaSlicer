#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/MatDb/MatDbInteractor.hpp"
#include "../Preset/ProjectInteractorFixtures.hpp"

TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "Switching printer config drops the MatDB link of an unmatched material",
    "[MatDbInteractor][matdb]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    auto& matdb_interactor  = project_interactor.matdb_interactor();
    const fs::path matdb_path = Tests::get_datadir() / "matdb" / "matdb-mini.zip";
    REQUIRE(matdb_interactor.init_client(matdb_path.string()));

    const std::string material_name = "Prusament PLA";
    const size_t slot_index         = 0;

    auto selected_material = [&]() -> const auto&
    { return preset_interactor.selected_printer_preset().materials.at(slot_index); };
    auto selected_matdb_uuid = [&]
    {
        const auto& selected_preset = preset_interactor.selected_printer_preset();
        return std::string{selected_preset.material_matdb_uuid(slot_index)};
    };

    select_printer_config(find_printer_config_id("c1-default"));

    // Link the slot to a MatDB material matched by the "Prusament PLA" preset.
    matdb_interactor.query(slot_index, "PLA", std::nullopt, false);
    const Slic3r::Biz::MatDb::MatDbItem* matdb_item = nullptr;
    const Slic3r::Biz::MatDb::PresetMatch* preset_match = nullptr;
    for (size_t i = 0, n = matdb_interactor.result().size(); i < n && !preset_match; ++i) {
        const auto& item = matdb_interactor.result().at(i);
        for (const auto& match : item.preset_matches) {
            if (match.preset_name == material_name) {
                matdb_item   = &item;
                preset_match = &match;
                break;
            }
        }
    }
    REQUIRE(preset_match != nullptr);
    const std::string matdb_uuid = matdb_item->material.uuid;
    REQUIRE(matdb_interactor.select_material_preset(
        slot_index,
        matdb_item->material,
        preset_match->preset_id
    ));
    REQUIRE(selected_material().short_name() == material_name);
    REQUIRE(selected_matdb_uuid() == matdb_uuid);

    const std::string new_hw_config_id = find_printer_config_id("c1-hf0.6");
    // Connect reports PETG, so "Prusament PETG" not matching a PLA material gets selected.
    const auto petg_material_types = connect_material_types(new_hw_config_id, slot_index, "PETG");

    SECTION("The material keeps its preset, so the MatDB link is kept")
    {
        select_printer_config(new_hw_config_id);
        CHECK(selected_material().short_name() == material_name);
        CHECK(selected_matdb_uuid() == matdb_uuid);
    }
    SECTION("Connect printer changes the material preset, so the MatDB link is dropped")
    {
        select_printer_config(new_hw_config_id, petg_material_types);
        REQUIRE(selected_material().short_name() == "Prusament PETG");
        CHECK(selected_matdb_uuid().empty());
    }
    SECTION("A material unknown to MatDB keeps its link")
    {
        const std::string unknown_uuid = "not-in-matdb";
        preset_interactor.set_material_matdb_uuid(slot_index, unknown_uuid);

        select_printer_config(new_hw_config_id, petg_material_types);
        REQUIRE(selected_material().short_name() == "Prusament PETG");
        CHECK(selected_matdb_uuid() == unknown_uuid);
    }
}
