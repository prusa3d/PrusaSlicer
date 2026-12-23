#include <algorithm>
#include <optional>
#include <ranges>

#include <catch2/catch_test_macros.hpp>
#include <boost/filesystem/path.hpp>
#include <fmt/format.h>
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/TestData.hpp"

#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/Preset/PresetSelectionCheck.hpp"
#include "Slic3r/Biz/Preset/IO/PresetSelectionState.hpp"
#include "Slic3r/Biz/Preset/IO/PresetSaver.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"
#include "ProjectInteractorFixtures.hpp"

using Slic3r::Biz::Preset::UnsavedChangesDialogMode;

template <typename T>
const T* find_if(const Slic3r::Biz::IObservableList<T>& list, const std::function<bool(const T&)>& predicate)
{
    for (size_t i = 0, n = list.size(); i < n; ++i) {
        if (predicate(list.at(i)))
            return &list.at(i);
    }
    return nullptr;
}

template <typename T>
const T* find_by_name(const Slic3r::Biz::IObservableList<T>& list, const std::string& name)
{
    return find_if<T>(list, [&](const T& item) { return item.name == name; });
}

// Removes the selected user preset the same way as the App does once the user confirmed it.
bool remove_user_preset(
    Slic3r::Biz::Preset::PresetInteractor& preset_interactor,
    Slic3r::Domain::Preset::PresetKind kind,
    size_t slot_index
)
{
    const Slic3r::Biz::Preset::UserPresetRemovalPlan plan =
        preset_interactor.user_preset_removal_plan(kind, slot_index);
    if (!Slic3r::Biz::Preset::PresetSelectionCheck::can_remove_user_preset(
            preset_interactor,
            plan
        ))
    {
        return false;
    }
    return preset_interactor.remove_user_preset(plan);
}

// Selects the first SLA printer of the bundle.
bool select_sla_printer(
    const Slic3r::Domain::Workbench& workbench,
    Slic3r::Biz::Preset::PresetInteractor& preset_interactor
)
{
    const auto& printer_items = preset_interactor.printer_configs().items();
    for (size_t i = 0, n = printer_items.size(); i < n; ++i) {
        const std::string hw_config_id = printer_items.at(i).hw_printer_config_id;
        const auto& hw_config = workbench.preset_bundle().printer_configs.at(hw_config_id);
        if (hw_config.technology == Slic3r::Domain::PrinterTechnology::SLA) {
            preset_interactor.select_printer_config(hw_config_id);
            return preset_interactor.selected_printer_preset().technology()
                == Slic3r::Domain::PrinterTechnology::SLA;
        }
    }
    return false;
}


TEST_CASE_METHOD(LoadedProjectInteractorFixture, "Preset Interactor Tests", "[PresetInteractor][preset]")
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto& printer_items = preset_interactor.printer_configs();
    REQUIRE(printer_items.items().size() > 0);

    auto switch_printer_and_verify = [&](const std::string& printer_name)     {
        std::optional<size_t> printer_idx;
        for (size_t i = 0, n = printer_items.items().size(); i < n; ++i) {
            const auto& item = printer_items.items().at(i);
            if (item.hw_printer_config_name == printer_name) {
                printer_idx = i;
                break;
            }
        }
        REQUIRE(printer_idx.has_value() == true);
        const auto& selected_printer = printer_items.items().at(printer_idx.value());
        preset_interactor.select_printer_config(selected_printer.hw_printer_config_id);

        const auto selected_printer_idx = printer_items.selected_index();
        REQUIRE(selected_printer_idx != Slic3r::Domain::INVALID_ID);
        REQUIRE(printer_items.items().at(selected_printer_idx).hw_printer_config_name == printer_name);
    };

    auto switch_print_and_verify = [&](const std::string& print_name) -> const auto&
    {
        const auto& p_ptr = find_by_name(preset_interactor.print_presets().items(), print_name);
        REQUIRE(p_ptr != nullptr);
        const auto& p = *p_ptr;
        REQUIRE(p.id.empty() == false);
        preset_interactor.select_print_preset(p.id);
        const auto& selected_idx = preset_interactor.print_presets().selected_index();
        REQUIRE(preset_interactor.print_presets().items().at(selected_idx).name == print_name);
        return p.id;
    };


    // Validate precondition: selected printer
    {
        const auto selected_printer_idx = printer_items.selected_index();
        REQUIRE(selected_printer_idx != Slic3r::Domain::INVALID_ID);
        REQUIRE(printer_items.items().at(selected_printer_idx).hw_printer_config_name.starts_with("Prusa CORE One"));
    }

    // Make sure the printer is switched to Prusa CORE One 0.4 HF
    switch_printer_and_verify("Prusa CORE One 0.4 HF");

    // Switch print to 0.20mm
    switch_print_and_verify("0.20mm");

    // Switch printer to Prusa CORE One 0.6 HF
    switch_printer_and_verify("Prusa CORE One 0.6 HF");

    // Verify that printer preset stays 0.20mm
    {
        const auto& print_presets = preset_interactor.print_presets();
        const auto print_preset_idx = print_presets.selected_index();
        REQUIRE(print_presets.items().at(print_preset_idx).name == "0.20mm");
    }

    {
        const auto user_preset_name = preset_dialog_manager.new_name;

        auto user_preset = find_if<Slic3r::Biz::Preset::PresetItem>(
            preset_interactor.print_presets().items(),
            [&](const auto& p) -> bool { return p.name == user_preset_name; }
        );
        REQUIRE(user_preset == nullptr);

        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Print,
            0,
            "brim_width",
            [](auto& p) { p.set(2.0); }
        );
        const auto* p20 = find_by_name(preset_interactor.print_presets().items(), "0.20mm");
        REQUIRE(p20 != nullptr);

        bool can_select = Slic3r::Biz::Preset::PresetSelectionCheck::can_select_print_preset(
            preset_interactor,
            p20->id
        );
        REQUIRE(can_select);
        const auto& hw_config = preset_interactor.current_printer_config();
        preset_interactor.select_print_preset(p20->id);
        fs::path saved_preset_path = Slic3r::Biz::Preset::IO::preset_path(
            bundle_paths,
            Slic3r::Domain::Preset::PresetKind::FdmPrint,
            preset_dialog_manager.new_name,
            hw_config.vendor_id,
            hw_config.repo_id
        );
        REQUIRE(fs::exists(saved_preset_path));

        user_preset = find_if<Slic3r::Biz::Preset::PresetItem>(
            preset_interactor.print_presets().items(),
            [&](const auto& p) -> bool { return p.name == user_preset_name; }
        );
        REQUIRE(user_preset != nullptr);

        preset_interactor.load_preset_bundle(bundle_paths);
        switch_printer_and_verify("Prusa CORE One 0.6 HF");
        user_preset = find_if<Slic3r::Biz::Preset::PresetItem>(
            preset_interactor.print_presets().items(),
            [&](const auto& p) -> bool { return p.name == user_preset_name; }
        );
        INFO(preset_interactor.current_printer_config().name);
        REQUIRE(user_preset != nullptr);
    }
}


TEST_CASE_METHOD(LoadedProjectInteractorFixture, "Unsaved SLA material changes are not lost when switching material", "[PresetInteractor][preset]")
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    preset_dialog_manager.operation = Slic3r::Biz::Preset::PresetDiffOperation::Discard;

    const auto& printer_items = preset_interactor.printer_configs().items();
    const Slic3r::Biz::Preset::PresetItem* sla_printer = nullptr;
    for (size_t i = 0, n = printer_items.size(); i < n; ++i) {
        const auto& item = printer_items.at(i);
        const auto& hw_config = workbench.preset_bundle().printer_configs.at(item.hw_printer_config_id);
        if (hw_config.technology == Slic3r::Domain::PrinterTechnology::SLA) {
            sla_printer = &item;
            break;
        }
    }
    REQUIRE(sla_printer != nullptr);
    preset_interactor.select_printer_config(sla_printer->hw_printer_config_id);
    REQUIRE(preset_interactor.selected_printer_preset().technology() == Slic3r::Domain::PrinterTechnology::SLA);

    const auto& selected_preset = preset_interactor.selected_printer_preset();
    REQUIRE(selected_preset.materials.size() == 1);
    const std::string selected_material_id = selected_preset.materials.front().id;

    std::string other_material_id;
    const auto& material_items = preset_interactor.material_presets().at(0).items();
    for (size_t i = 0, n = material_items.size(); i < n; ++i) {
        if (material_items.at(i).id != selected_material_id) {
            other_material_id = material_items.at(i).id;
            break;
        }
    }
    REQUIRE(!other_material_id.empty());

    // Without modifications, switching the material does not need to ask anything.
    REQUIRE(Slic3r::Biz::Preset::PresetSelectionCheck::can_select_material_preset(
        preset_interactor, 0, other_material_id
    ));
    REQUIRE(preset_dialog_manager.unsaved_changes_dialog_calls == 0);

    const double exposure_time = std::get<Slic3r::Domain::SLAMaterialSettings>(
        selected_preset.materials.front().values
    ).items.opt("exposure_time").get<double>();
    preset_interactor.set_preset_value(
        Slic3r::Domain::SLAConfigLocation::Material,
        0,
        "exposure_time",
        [exposure_time](auto& item) { item.set(exposure_time + 1.0); }
    );

    // The modified material must be offered to the user instead of being silently dropped.
    REQUIRE(Slic3r::Biz::Preset::PresetSelectionCheck::can_select_material_preset(
        preset_interactor, 0, other_material_id
    ));
    CHECK(preset_dialog_manager.unsaved_changes_dialog_calls == 1);
}

TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "Switching printer config keeps the material with the same short name",
    "[PresetInteractor][preset]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();

    // Not the default material, so keeping it isn't just a fallback to the default.
    const std::string material_name = "Prusament PETG";
    const size_t slot_index         = 0;

    auto selected_material_name = [&]
    {
        const auto& materials = preset_interactor.material_presets().at(slot_index);
        return materials.items().at(materials.selected_index()).name;
    };
    auto selected_material = [&]() -> const auto&
    { return preset_interactor.selected_printer_preset().materials.at(slot_index); };

    select_printer_config(find_printer_config_id("c1-default"));
    const auto* petg =
        find_by_name(preset_interactor.material_presets().at(slot_index).items(), material_name);
    REQUIRE(petg != nullptr);
    preset_interactor.select_material_preset(slot_index, petg->id, true);
    REQUIRE(selected_material_name() == material_name);
    REQUIRE(selected_material().short_name() == material_name);

    const std::string new_hw_config_id = find_printer_config_id("c1-hf0.6");

    auto check_material_kept = [&]
    {
        CHECK(selected_material_name() == material_name);
        CHECK(selected_material().short_name() == material_name);
    };

    SECTION("select_printer_config")
    {
        select_printer_config(new_hw_config_id);
        check_material_kept();
    }
    SECTION("select_external_printer_config (local physical printer)")
    {
        const auto hw_config = workbench.preset_bundle().printer_configs.at(new_hw_config_id);
        REQUIRE(preset_interactor.select_external_printer_config(hw_config).has_value());
        REQUIRE(preset_interactor.current_printer_config().name == hw_config.name);
        check_material_kept();
    }
    SECTION("Connect printer reports a different material type")
    {
        select_printer_config(
            new_hw_config_id,
            connect_material_types(new_hw_config_id, slot_index, "PLA")
        );

        // the reported material type wins over the previous selection
        const auto it = selected_material().config_box().find("filament_type");
        REQUIRE(it.item != nullptr);
        CHECK(it.item->get<std::string>() == "PLA");
    }
}

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "Removing a user print preset selects the preset it inherits from", "[PresetInteractor][preset]")
{
    using Slic3r::Biz::Preset::UserPresetRemovalPlan;
    using Slic3r::Domain::Preset::PresetKind;

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    preset_dialog_manager.operation = Slic3r::Biz::Preset::PresetDiffOperation::Discard;

    const auto& selected_preset = preset_interactor.selected_printer_preset();
    REQUIRE(selected_preset.print.origin == Slic3r::Domain::Preset::PresetOrigin::System);
    REQUIRE(!preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
    const std::string system_print_id = selected_preset.print.id;
    CHECK(
        preset_interactor.user_preset_removal_plan(PresetKind::FdmPrint, 0).status
        == UserPresetRemovalPlan::Status::NotUserPreset
    );

    // Save the modified system print preset as a user one, it gets selected.
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [](auto& p) { p.set(2.0); }
    );
    preset_interactor.save_user_preset(PresetKind::FdmPrint, 0);
    REQUIRE(preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));

    // The system preset which the user one was saved from is going to be selected instead.
    const UserPresetRemovalPlan plan =
        preset_interactor.user_preset_removal_plan(PresetKind::FdmPrint, 0);
    CHECK(plan.is_removable());
    CHECK(plan.kind == PresetKind::FdmPrint);
    CHECK(plan.id == selected_preset.print.id);
    CHECK(plan.name == preset_dialog_manager.new_name);
    CHECK(plan.ids_to_select == std::map<size_t, std::string>{{0, system_print_id}});
    CHECK(!plan.used_in_other_config_containers);

    const auto& hw_config = preset_interactor.current_printer_config();
    const fs::path user_preset_path = Slic3r::Biz::Preset::IO::preset_path(
        bundle_paths,
        PresetKind::FdmPrint,
        preset_dialog_manager.new_name,
        hw_config.vendor_id,
        hw_config.repo_id
    );
    REQUIRE(fs::exists(user_preset_path));
    REQUIRE(
        find_by_name(preset_interactor.print_presets().items(), preset_dialog_manager.new_name)
    );

    SECTION("without unsaved changes")
    {
        REQUIRE(remove_user_preset(preset_interactor, PresetKind::FdmPrint, 0));
        CHECK(preset_dialog_manager.unsaved_changes_dialog_calls == 0);
    }

    SECTION("with unsaved changes")
    {
        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Print,
            0,
            "brim_width",
            [](auto& p) { p.set(3.0); }
        );
        REQUIRE(remove_user_preset(preset_interactor, PresetKind::FdmPrint, 0));
        CHECK(preset_dialog_manager.unsaved_changes_dialog_calls == 1);
        // The changes can't be saved, they would be removed together with the preset.
        // The removal can still be canceled.
        CHECK(preset_dialog_manager.last_dialog_mode == UnsavedChangesDialogMode::NoSave);
    }

    CHECK(!fs::exists(user_preset_path));
    CHECK(
        !find_by_name(preset_interactor.print_presets().items(), preset_dialog_manager.new_name)
    );
    CHECK(!preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
    CHECK(preset_interactor.selected_printer_preset().print.id == system_print_id);
    const auto& print_presets = preset_interactor.print_presets();
    CHECK(print_presets.items().at(print_presets.selected_index()).id == system_print_id);
}

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "Removed user print preset is kept as a project preset by other config containers", "[PresetInteractor][preset]")
{
    using Slic3r::Domain::Preset::PresetKind;
    using Slic3r::Domain::Preset::PresetOrigin;

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();

    const std::string system_print_id = preset_interactor.selected_printer_preset().print.id;
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [](auto& p) { p.set(2.0); }
    );
    preset_interactor.save_user_preset(PresetKind::FdmPrint, 0);
    REQUIRE(preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
    const std::string user_print_id = preset_interactor.selected_printer_preset().print.id;

    // The second and the third config container use the user print preset too.
    const auto first_id  = project_interactor.selected_config_container_id();
    const auto second_id = project_interactor.duplicate_config_container(first_id);
    REQUIRE(preset_interactor.selected_printer_preset().print.id == user_print_id);
    const auto third_id = project_interactor.duplicate_config_container(first_id);
    REQUIRE(preset_interactor.selected_printer_preset().print.id == user_print_id);

    project_interactor.select_config_container(first_id);
    // The user is informed about it by the confirmation of the removal.
    CHECK(
        preset_interactor.user_preset_removal_plan(PresetKind::FdmPrint, 0)
            .used_in_other_config_containers
    );
    REQUIRE(remove_user_preset(preset_interactor, PresetKind::FdmPrint, 0));
    REQUIRE(preset_interactor.selected_printer_preset().print.id == system_print_id);

    for (const auto other_id : {second_id, third_id}) {
        const auto* other_container =
            project_interactor.selected_project().find_config_container(other_id);
        REQUIRE(other_container != nullptr);
        const auto& other_print = other_container->selected_preset().print;
        CHECK(other_print.id == user_print_id);
        CHECK(other_print.origin == PresetOrigin::Runtime);

        project_interactor.select_config_container(other_id);
        CHECK(preset_interactor.selected_printer_preset().print.id == user_print_id);
        CHECK(!preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
        const auto& print_presets = preset_interactor.print_presets();
        REQUIRE(print_presets.selected_index() < print_presets.items().size());
        const auto& selected_item = print_presets.items().at(print_presets.selected_index());
        CHECK(selected_item.id == user_print_id);
        CHECK(selected_item.origin == PresetOrigin::Runtime);

        // Both config containers share a single project preset.
        size_t project_preset_count = 0;
        for (size_t index = 0, n = print_presets.items().size(); index < n; ++index) {
            if (print_presets.items().at(index).id == user_print_id) {
                ++project_preset_count;
            }
        }
        CHECK(project_preset_count == 1);
    }
}

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "Removing a user material preset selects the preset it inherits from", "[PresetInteractor][preset]")
{
    using Slic3r::Domain::Preset::PresetKind;

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();

    const auto& selected_preset = preset_interactor.selected_printer_preset();
    REQUIRE(!selected_preset.materials.empty());
    REQUIRE(
        selected_preset.materials.front().origin == Slic3r::Domain::Preset::PresetOrigin::System
    );
    const std::string system_material_id = selected_preset.materials.front().id;

    preset_interactor.save_user_preset(PresetKind::FdmMaterial, 0);
    REQUIRE(preset_interactor.is_user_preset_selected(PresetKind::FdmMaterial, 0));

    const auto& hw_config = preset_interactor.current_printer_config();
    const fs::path user_preset_path = Slic3r::Biz::Preset::IO::preset_path(
        bundle_paths,
        PresetKind::FdmMaterial,
        preset_dialog_manager.new_name,
        hw_config.vendor_id,
        hw_config.repo_id
    );
    REQUIRE(fs::exists(user_preset_path));

    REQUIRE(remove_user_preset(preset_interactor, PresetKind::FdmMaterial, 0));

    CHECK(!fs::exists(user_preset_path));
    CHECK(!find_by_name(
        preset_interactor.material_presets().at(0).items(),
        preset_dialog_manager.new_name
    ));
    CHECK(!preset_interactor.is_user_preset_selected(PresetKind::FdmMaterial, 0));
    CHECK(preset_interactor.selected_printer_preset().materials.front().id == system_material_id);
}

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "User preset is not removed by a removal plan made for another selection", "[PresetInteractor][preset]")
{
    using Slic3r::Biz::Preset::UserPresetRemovalPlan;
    using Slic3r::Domain::Preset::PresetKind;

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();

    const auto& selected_preset = preset_interactor.selected_printer_preset();
    const std::string system_print_id = selected_preset.print.id;
    preset_interactor.save_user_preset(PresetKind::FdmPrint, 0);
    REQUIRE(preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));

    const auto& hw_config = preset_interactor.current_printer_config();
    const fs::path user_preset_path = Slic3r::Biz::Preset::IO::preset_path(
        bundle_paths,
        PresetKind::FdmPrint,
        preset_dialog_manager.new_name,
        hw_config.vendor_id,
        hw_config.repo_id
    );
    REQUIRE(fs::exists(user_preset_path));

    const UserPresetRemovalPlan plan =
        preset_interactor.user_preset_removal_plan(PresetKind::FdmPrint, 0);
    REQUIRE(plan.is_removable());

    // Another preset is selected after the removal was planned.
    preset_interactor.select_print_preset(system_print_id);
    REQUIRE(selected_preset.print.id == system_print_id);
    CHECK(!preset_interactor.is_user_preset_removal_plan_valid(plan));

    // The user isn't asked about the unsaved changes for a plan which isn't valid anymore.
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [](auto& p) { p.set(2.0); }
    );
    CHECK(!Slic3r::Biz::Preset::PresetSelectionCheck::can_remove_user_preset(
        preset_interactor,
        plan
    ));
    CHECK(preset_dialog_manager.unsaved_changes_dialog_calls == 0);

    CHECK(!preset_interactor.remove_user_preset(plan));
    CHECK(fs::exists(user_preset_path));
    CHECK(find_by_name(preset_interactor.print_presets().items(), preset_dialog_manager.new_name));
    CHECK(selected_preset.print.id == system_print_id);
}

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "User preset sharing its file with other presets is not removed", "[PresetInteractor][preset]")
{
    using Slic3r::Domain::Preset::PresetKind;

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();

    const auto& selected_preset = preset_interactor.selected_printer_preset();
    preset_dialog_manager.new_name = "first";
    preset_interactor.save_user_preset(PresetKind::FdmPrint, 0);
    const std::string first_root_id = selected_preset.print.root_id;
    preset_dialog_manager.new_name = "second";
    preset_interactor.save_user_preset(PresetKind::FdmPrint, 0);
    REQUIRE(preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
    const std::string second_root_id = selected_preset.print.root_id;
    REQUIRE(second_root_id != first_root_id);
    CHECK(preset_interactor.user_preset_removal_plan(PresetKind::FdmPrint, 0).is_removable());

    const auto& hw_config = preset_interactor.current_printer_config();
    const fs::path second_path = Slic3r::Biz::Preset::IO::preset_path(
        bundle_paths,
        PresetKind::FdmPrint,
        "second",
        hw_config.vendor_id,
        hw_config.repo_id
    );
    REQUIRE(fs::exists(second_path));

    // Both presets are loaded from the same file (as if it was written by hand).
    auto& nodes = workbench.preset_bundle()
                      .vendor_bundles.at(hw_config.vendor_id)
                      .presets.at(PresetKind::FdmPrint);
    for (auto& node : nodes) {
        if (node.id == first_root_id || node.id == second_root_id) {
            node.user_file = second_path.string();
        }
    }

    const Slic3r::Biz::Preset::UserPresetRemovalPlan plan =
        preset_interactor.user_preset_removal_plan(PresetKind::FdmPrint, 0);
    CHECK(plan.status == Slic3r::Biz::Preset::UserPresetRemovalPlan::Status::FileShared);
    CHECK(plan.name == "second");
    CHECK(!remove_user_preset(preset_interactor, PresetKind::FdmPrint, 0));
    CHECK(!preset_interactor.remove_user_preset(plan));
    CHECK(fs::exists(second_path));
    CHECK(preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
    CHECK(selected_preset.print.root_id == second_root_id);
}

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "User preset sharing its root node with other presets is not removed", "[PresetInteractor][preset]")
{
    using Slic3r::Biz::Preset::UserPresetRemovalPlan;
    using Slic3r::Domain::Preset::PresetKind;

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();

    const auto& selected_preset = preset_interactor.selected_printer_preset();
    preset_dialog_manager.new_name = "first";
    preset_interactor.save_user_preset(PresetKind::FdmPrint, 0);
    REQUIRE(preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));

    const auto& hw_config = preset_interactor.current_printer_config();
    const fs::path first_path = Slic3r::Biz::Preset::IO::preset_path(
        bundle_paths,
        PresetKind::FdmPrint,
        "first",
        hw_config.vendor_id,
        hw_config.repo_id
    );
    REQUIRE(fs::exists(first_path));

    auto& nodes = workbench.preset_bundle()
                      .vendor_bundles.at(hw_config.vendor_id)
                      .presets.at(PresetKind::FdmPrint);
    const auto root_it = std::ranges::find_if(
        nodes,
        [&](const auto& node) { return node.id == selected_preset.print.root_id; }
    );
    REQUIRE(root_it != nodes.end());
    REQUIRE(root_it->variants.size() == 1);

    // The root node got another variant (as if the file was written by hand).
    auto variant = root_it->variants.front();
    variant.id   = "another-variant-id";

    SECTION("A variant of another name is another preset")
    {
        variant.name = "second";
        root_it->variants.push_back(variant);

        const UserPresetRemovalPlan plan =
            preset_interactor.user_preset_removal_plan(PresetKind::FdmPrint, 0);
        CHECK(plan.status == UserPresetRemovalPlan::Status::FileShared);
        CHECK(plan.name == "first");
        CHECK(!remove_user_preset(preset_interactor, PresetKind::FdmPrint, 0));
        CHECK(!preset_interactor.remove_user_preset(plan));
        CHECK(fs::exists(first_path));
        CHECK(preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
    }

    SECTION("A variant of the same name is the same preset")
    {
        root_it->variants.push_back(variant);

        CHECK(preset_interactor.user_preset_removal_plan(PresetKind::FdmPrint, 0).is_removable());
    }
}

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "User preset saved from another user preset gets its own file", "[PresetInteractor][preset]")
{
    using Slic3r::Domain::Preset::PresetKind;

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();

    const auto& selected_preset = preset_interactor.selected_printer_preset();
    const auto& hw_config       = preset_interactor.current_printer_config();
    const auto preset_path = [&](const std::string& name)
    {
        return Slic3r::Biz::Preset::IO::preset_path(
            bundle_paths,
            PresetKind::FdmPrint,
            name,
            hw_config.vendor_id,
            hw_config.repo_id
        );
    };
    const auto node_user_file = [&](const std::string& root_id) -> std::optional<std::string>
    {
        const auto& nodes = workbench.preset_bundle()
                                .vendor_bundles.at(hw_config.vendor_id)
                                .presets.at(PresetKind::FdmPrint);
        for (const auto& node : nodes) {
            if (node.id == root_id) {
                return node.user_file;
            }
        }
        return std::nullopt;
    };

    preset_dialog_manager.new_name = "first";
    preset_interactor.save_user_preset(PresetKind::FdmPrint, 0);
    const std::string first_root_id = selected_preset.print.root_id;
    CHECK(node_user_file(first_root_id) == preset_path("first").string());

    // Saved from the user preset "first", but it is not stored in the file of "first".
    preset_dialog_manager.new_name = "second";
    preset_interactor.save_user_preset(PresetKind::FdmPrint, 0);
    REQUIRE(preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
    const std::string second_root_id = selected_preset.print.root_id;
    REQUIRE(second_root_id != first_root_id);
    CHECK(node_user_file(first_root_id) == preset_path("first").string());
    CHECK(node_user_file(second_root_id) == preset_path("second").string());

    // So the presets don't share a file and "second" is removed without "first".
    CHECK(preset_interactor.user_preset_removal_plan(PresetKind::FdmPrint, 0).is_removable());
    REQUIRE(remove_user_preset(preset_interactor, PresetKind::FdmPrint, 0));
    CHECK(!fs::exists(preset_path("second")));
    CHECK(fs::exists(preset_path("first")));
    CHECK(!find_by_name(preset_interactor.print_presets().items(), "second"));
    CHECK(find_by_name(preset_interactor.print_presets().items(), "first"));
}

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "Removing a user print preset of an SLA printer resolves the unsaved print changes", "[PresetInteractor][preset]")
{
    using Slic3r::Domain::Preset::PresetKind;

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    preset_dialog_manager.operation = Slic3r::Biz::Preset::PresetDiffOperation::Discard;
    REQUIRE(select_sla_printer(workbench, preset_interactor));

    const auto& selected_preset = preset_interactor.selected_printer_preset();
    REQUIRE(selected_preset.print.origin == Slic3r::Domain::Preset::PresetOrigin::System);
    const std::string system_print_id = selected_preset.print.id;

    const auto set_pad_wall_thickness = [&](double thickness)
    {
        preset_interactor.set_preset_value(
            Slic3r::Domain::SLAConfigLocation::Print,
            0,
            "pad_wall_thickness",
            [thickness](auto& item) { item.set(thickness); }
        );
    };

    // The settings dialogs pass the FDM kinds for SLA printers too.
    set_pad_wall_thickness(3.0);
    preset_interactor.save_user_preset(PresetKind::FdmPrint, 0);
    REQUIRE(preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
    REQUIRE(selected_preset.print.kind == PresetKind::SlaPrint);

    set_pad_wall_thickness(4.0);
    const size_t dialog_calls = preset_dialog_manager.unsaved_changes_dialog_calls;
    REQUIRE(remove_user_preset(preset_interactor, PresetKind::FdmPrint, 0));

    // The unsaved changes of the print preset are resolved, not the ones of the material.
    CHECK(preset_dialog_manager.unsaved_changes_dialog_calls == dialog_calls + 1);
    CHECK(preset_dialog_manager.last_dialog_mode == UnsavedChangesDialogMode::NoSave);
    CHECK(!preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
    CHECK(selected_preset.print.id == system_print_id);
    CHECK(
        !find_by_name(preset_interactor.print_presets().items(), preset_dialog_manager.new_name)
    );
}

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "Removed user print preset is kept by other config containers of a printer stored in the project", "[PresetInteractor][preset]")
{
    using Slic3r::Domain::Preset::PresetKind;
    using Slic3r::Domain::Preset::PresetOrigin;

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    preset_dialog_manager.operation = Slic3r::Biz::Preset::PresetDiffOperation::Discard;

    // A project with a printer which is stored in the project only, as if loaded from a 3mf.
    auto metadata = preset_interactor.selected_printer_preset().metadata();
    metadata.hw_config.id               = "project-printer";
    metadata.hw_config.name             = "Project printer";
    metadata.hw_config.visual.thumbnail = "project-printer.png";
    const auto project_id = project_interactor.new_project_with_preset(
        metadata,
        preset_interactor.selected_printer_preset().config()
    );
    REQUIRE(project_id.has_value());
    REQUIRE(project_interactor.selected_project_id() == project_id.value());
    REQUIRE(!workbench.preset_bundle().printer_configs.contains(
        preset_interactor.selected_printer_preset().hw_config.id
    ));

    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [](auto& p) { p.set(2.0); }
    );
    preset_interactor.save_user_preset(PresetKind::FdmPrint, 0);
    REQUIRE(preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
    const std::string user_print_id = preset_interactor.selected_printer_preset().print.id;

    // The second config container uses the user print preset too.
    const auto first_id  = project_interactor.selected_config_container_id();
    const auto second_id = project_interactor.duplicate_config_container(first_id);
    REQUIRE(preset_interactor.selected_printer_preset().print.id == user_print_id);

    project_interactor.select_config_container(first_id);
    REQUIRE(remove_user_preset(preset_interactor, PresetKind::FdmPrint, 0));
    REQUIRE(preset_interactor.selected_printer_preset().print.id != user_print_id);

    // The presets of such a printer are stored in the project, the removed one must stay there.
    const auto* second_container =
        project_interactor.selected_project().find_config_container(second_id);
    REQUIRE(second_container != nullptr);
    CHECK(second_container->selected_preset().print.id == user_print_id);
    CHECK(second_container->selected_preset().print.origin == PresetOrigin::Runtime);

    project_interactor.select_config_container(second_id);
    CHECK(preset_interactor.selected_printer_preset().print.id == user_print_id);
    CHECK(!preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
    const auto& print_presets = preset_interactor.print_presets();
    REQUIRE(print_presets.selected_index() < print_presets.items().size());
    const auto& selected_item = print_presets.items().at(print_presets.selected_index());
    CHECK(selected_item.id == user_print_id);
    CHECK(selected_item.origin == PresetOrigin::Runtime);
}

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "User preset is removed only if its file is removed", "[PresetInteractor][preset]")
{
    using Slic3r::Domain::Preset::PresetKind;

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    preset_dialog_manager.operation = Slic3r::Biz::Preset::PresetDiffOperation::Discard;

    const auto& selected_preset = preset_interactor.selected_printer_preset();
    const std::string system_print_id = selected_preset.print.id;
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [](auto& p) { p.set(2.0); }
    );
    preset_interactor.save_user_preset(PresetKind::FdmPrint, 0);
    REQUIRE(preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
    const std::string user_print_id = selected_preset.print.id;

    const auto& hw_config = preset_interactor.current_printer_config();
    const fs::path user_preset_path = Slic3r::Biz::Preset::IO::preset_path(
        bundle_paths,
        PresetKind::FdmPrint,
        preset_dialog_manager.new_name,
        hw_config.vendor_id,
        hw_config.repo_id
    );
    REQUIRE(fs::exists(user_preset_path));

    SECTION("the preset stays selected when its file can't be removed")
    {
        // A directory which isn't empty can't be removed like a file.
        fs::remove(user_preset_path);
        fs::create_directories(user_preset_path / "content");

        const auto set_brim_width = [&](double width)
        {
            preset_interactor.set_preset_value(
                Slic3r::Domain::FDMConfigLocation::Print,
                0,
                "brim_width",
                [width](auto& p) { p.set(width); }
            );
        };
        const auto brim_width = [&]
        {
            return std::get<Slic3r::Domain::PrintSettings>(selected_preset.print.values)
                .items.opt("brim_width")
                .get<double>();
        };

        // The user decides to transfer the unsaved change, but the removal fails then.
        preset_dialog_manager.operation = Slic3r::Biz::Preset::PresetDiffOperation::Transfer;
        set_brim_width(3.0);
        CHECK(!remove_user_preset(preset_interactor, PresetKind::FdmPrint, 0));
        CHECK(preset_dialog_manager.unsaved_changes_dialog_calls == 1);

        CHECK(fs::exists(user_preset_path));
        CHECK(preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
        CHECK(selected_preset.print.id == user_print_id);
        CHECK(brim_width() == 3.0);
        CHECK(find_by_name(
            preset_interactor.print_presets().items(),
            preset_dialog_manager.new_name
        ));

        // The decision made for the failed removal isn't applied by a later preset switch.
        set_brim_width(2.0);
        REQUIRE(Slic3r::Biz::Preset::PresetSelectionCheck::can_select_print_preset(
            preset_interactor,
            system_print_id
        ));
        CHECK(preset_dialog_manager.unsaved_changes_dialog_calls == 1);
        preset_interactor.select_print_preset(system_print_id);
        REQUIRE(selected_preset.print.id == system_print_id);
        CHECK(brim_width() != 3.0);
    }

    SECTION("a missing file is not an error")
    {
        fs::remove(user_preset_path);

        REQUIRE(remove_user_preset(preset_interactor, PresetKind::FdmPrint, 0));
        CHECK(!preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
        CHECK(selected_preset.print.id == system_print_id);
        CHECK(!find_by_name(
            preset_interactor.print_presets().items(),
            preset_dialog_manager.new_name
        ));
    }
}

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "Removed user printer preset is kept with the presets below it by other config containers", "[PresetInteractor][preset]")
{
    using Slic3r::Domain::Preset::PresetKind;
    using Slic3r::Domain::Preset::PresetOrigin;

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();

    const std::string system_printer_id = preset_interactor.selected_printer_preset().printer.id;
    preset_interactor.save_user_preset(PresetKind::FdmPrinter, 0);
    REQUIRE(preset_interactor.is_user_preset_selected(PresetKind::FdmPrinter, 0));
    const std::string user_printer_id = preset_interactor.selected_printer_preset().printer.id;
    REQUIRE(user_printer_id != system_printer_id);

    const auto& hw_config = preset_interactor.current_printer_config();
    const fs::path user_preset_path = Slic3r::Biz::Preset::IO::preset_path(
        bundle_paths,
        PresetKind::FdmPrinter,
        preset_dialog_manager.new_name,
        hw_config.vendor_id,
        hw_config.repo_id
    );
    REQUIRE(fs::exists(user_preset_path));

    // The second config container uses the user printer preset too.
    const auto first_id  = project_interactor.selected_config_container_id();
    const auto second_id = project_interactor.duplicate_config_container(first_id);
    REQUIRE(preset_interactor.selected_printer_preset().printer.id == user_printer_id);

    project_interactor.select_config_container(first_id);
    CHECK(
        preset_interactor.user_preset_removal_plan(PresetKind::FdmPrinter, 0)
            .used_in_other_config_containers
    );
    REQUIRE(remove_user_preset(preset_interactor, PresetKind::FdmPrinter, 0));

    CHECK(!fs::exists(user_preset_path));
    CHECK(!preset_interactor.is_user_preset_selected(PresetKind::FdmPrinter, 0));
    CHECK(preset_interactor.selected_printer_preset().printer.id == system_printer_id);
    // The project presets are listed in all the config containers of the project.
    const auto* kept_item =
        find_by_name(preset_interactor.printer_presets().items(), preset_dialog_manager.new_name);
    REQUIRE(kept_item != nullptr);
    CHECK(kept_item->origin == PresetOrigin::Runtime);

    // The presets below a printer preset are evaluated for it, so the second config container
    // keeps all of them as project presets.
    const auto* second_container =
        project_interactor.selected_project().find_config_container(second_id);
    REQUIRE(second_container != nullptr);
    const auto& second_preset = second_container->selected_preset();
    CHECK(second_preset.printer.id == user_printer_id);
    CHECK(second_preset.printer.origin == PresetOrigin::Runtime);
    CHECK(second_preset.print.origin == PresetOrigin::Runtime);
    REQUIRE(!second_preset.tools.empty());
    for (const auto& tool_print : second_preset.tools) {
        CHECK(tool_print.origin == PresetOrigin::Runtime);
    }
    REQUIRE(!second_preset.materials.empty());
    for (const auto& material : second_preset.materials) {
        CHECK(material.origin == PresetOrigin::Runtime);
    }

    const std::string second_print_id    = second_preset.print.id;
    const std::string second_material_id = second_preset.materials.front().id;

    project_interactor.select_config_container(second_id);
    CHECK(preset_interactor.selected_printer_preset().printer.id == user_printer_id);
    CHECK(!preset_interactor.is_user_preset_selected(PresetKind::FdmPrinter, 0));

    const auto selected_item = [](const auto& presets) -> const Slic3r::Biz::Preset::PresetItem&
    {
        REQUIRE(presets.selected_index() < presets.items().size());
        return presets.items().at(presets.selected_index());
    };
    CHECK(selected_item(preset_interactor.printer_presets()).id == user_printer_id);
    CHECK(selected_item(preset_interactor.printer_presets()).origin == PresetOrigin::Runtime);
    CHECK(selected_item(preset_interactor.print_presets()).id == second_print_id);
    CHECK(selected_item(preset_interactor.print_presets()).origin == PresetOrigin::Runtime);
    const auto& material_presets = preset_interactor.material_presets().at(0);
    CHECK(selected_item(material_presets).id == second_material_id);
    CHECK(selected_item(material_presets).origin == PresetOrigin::Runtime);
}

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "Removed user print preset is kept as a project preset by other projects", "[PresetInteractor][preset]")
{
    using Slic3r::Domain::Preset::PresetKind;
    using Slic3r::Domain::Preset::PresetOrigin;

    const auto first_project_id = project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();

    const std::string system_print_id = preset_interactor.selected_printer_preset().print.id;
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [](auto& p) { p.set(2.0); }
    );
    preset_interactor.save_user_preset(PresetKind::FdmPrint, 0);
    REQUIRE(preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
    const std::string user_print_id  = preset_interactor.selected_printer_preset().print.id;
    const auto first_container_id    = project_interactor.selected_config_container_id();

    // Another open project uses the user print preset too.
    const auto second_project_id = project_interactor.new_project();
    REQUIRE(second_project_id != first_project_id);
    REQUIRE(project_interactor.selected_project_id() == second_project_id);
    // A new project gets the last selection of the user, which is the saved preset.
    REQUIRE(preset_interactor.selected_printer_preset().print.id == user_print_id);

    CHECK(
        preset_interactor.user_preset_removal_plan(PresetKind::FdmPrint, 0)
            .used_in_other_config_containers
    );
    REQUIRE(remove_user_preset(preset_interactor, PresetKind::FdmPrint, 0));
    CHECK(preset_interactor.selected_printer_preset().print.id == system_print_id);
    CHECK(
        !find_by_name(preset_interactor.print_presets().items(), preset_dialog_manager.new_name)
    );

    // The project which isn't selected keeps the removed preset.
    const auto* first_container =
        workbench.projects().at(first_project_id).find_config_container(first_container_id);
    REQUIRE(first_container != nullptr);
    CHECK(first_container->selected_preset().print.id == user_print_id);
    CHECK(first_container->selected_preset().print.origin == PresetOrigin::Runtime);

    project_interactor.select_project(first_project_id);
    REQUIRE(project_interactor.selected_project_id() == first_project_id);
    CHECK(preset_interactor.selected_printer_preset().print.id == user_print_id);
    CHECK(!preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
    const auto& print_presets = preset_interactor.print_presets();
    REQUIRE(print_presets.selected_index() < print_presets.items().size());
    const auto& selected_item = print_presets.items().at(print_presets.selected_index());
    CHECK(selected_item.id == user_print_id);
    CHECK(selected_item.origin == PresetOrigin::Runtime);
}

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "Saving the print and tool print presets of a printer without more tools saves the print preset", "[PresetInteractor][preset]")
{
    using Slic3r::Domain::Preset::PresetKind;
    using Slic3r::Domain::Preset::PresetOrigin;

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto& selected_preset = preset_interactor.selected_printer_preset();

    const auto user_preset_path = [&](PresetKind kind)
    {
        const auto& hw_config = preset_interactor.current_printer_config();
        return Slic3r::Biz::Preset::IO::preset_path(
            bundle_paths,
            kind,
            preset_dialog_manager.new_name,
            hw_config.vendor_id,
            hw_config.repo_id
        );
    };

    SECTION("FDM printer with a single tool")
    {
        REQUIRE(selected_preset.tools.size() == 1);
        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Print,
            0,
            "brim_width",
            [](auto& p) { p.set(2.0); }
        );

        preset_interactor.save_user_tool_print_presets();

        CHECK(preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
        CHECK(selected_preset.print.kind == PresetKind::FdmPrint);
        CHECK(selected_preset.print.name == preset_dialog_manager.new_name);
        CHECK(fs::exists(user_preset_path(PresetKind::FdmPrint)));
        // The only tool print preset isn't saved.
        CHECK(selected_preset.tools.front().origin == PresetOrigin::System);
    }

    SECTION("SLA printer")
    {
        REQUIRE(select_sla_printer(workbench, preset_interactor));
        REQUIRE(selected_preset.tools.empty());
        preset_interactor.set_preset_value(
            Slic3r::Domain::SLAConfigLocation::Print,
            0,
            "pad_wall_thickness",
            [](auto& item) { item.set(3.0); }
        );

        preset_interactor.save_user_tool_print_presets();

        CHECK(preset_interactor.is_user_preset_selected(PresetKind::SlaPrint, 0));
        CHECK(selected_preset.print.kind == PresetKind::SlaPrint);
        CHECK(selected_preset.print.name == preset_dialog_manager.new_name);
        CHECK(fs::exists(user_preset_path(PresetKind::SlaPrint)));
    }

    CHECK(find_by_name(preset_interactor.print_presets().items(), preset_dialog_manager.new_name));
}

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "Saving the print and tool print presets of a printer with more tools", "[PresetInteractor][preset]")
{
    using Slic3r::Domain::Preset::PresetKind;
    using Slic3r::Domain::Preset::PresetOrigin;

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();

    // The XL configs of the test bundle have no printer presets, so a CORE One gets a second tool.
    auto two_tools_config =
        workbench.preset_bundle().printer_configs.at(find_printer_config_id("c1-default"));
    two_tools_config.tool_count = 2;
    two_tools_config.tools.push_back(two_tools_config.tools.front());
    REQUIRE(preset_interactor.select_external_printer_config(two_tools_config).has_value());

    const auto& selected_preset = preset_interactor.selected_printer_preset();
    REQUIRE(selected_preset.tools.size() == 2);
    REQUIRE(selected_preset.materials.size() == 2);
    const std::string system_print_id      = selected_preset.print.id;
    const std::string system_tool_print_id = selected_preset.tools.front().id;

    const auto is_saved = [&](PresetKind kind, const std::string& name)
    {
        const auto& hw_config = preset_interactor.current_printer_config();
        return fs::exists(Slic3r::Biz::Preset::IO::preset_path(
            bundle_paths,
            kind,
            name,
            hw_config.vendor_id,
            hw_config.repo_id
        ));
    };
    const auto check_user_preset = [&](const auto& preset, const std::string& name)
    {
        CHECK(preset.origin == PresetOrigin::User);
        CHECK(preset.name == name);
        CHECK(is_saved(preset.kind, name));
    };
    auto& new_names = preset_dialog_manager.new_print_tool_names;

    SECTION("The print preset and the tool print presets of both tools")
    {
        preset_interactor.save_user_tool_print_presets();

        check_user_preset(selected_preset.print, "print_test");
        check_user_preset(selected_preset.tools.at(0), "tool1_test");
        check_user_preset(selected_preset.tools.at(1), "tool2_test");
        CHECK(find_by_name(preset_interactor.print_presets().items(), "print_test"));
        CHECK(preset_dialog_manager.unsaved_changes_dialog_calls == 0);
    }

    SECTION("Only the tool print preset of the second tool")
    {
        new_names.at(PresetKind::FdmPrint)     = {""};
        new_names.at(PresetKind::FdmToolPrint) = {"", "tool2_test"};
        preset_interactor.save_user_tool_print_presets();

        CHECK(selected_preset.print.id == system_print_id);
        CHECK(selected_preset.tools.at(0).id == system_tool_print_id);
        check_user_preset(selected_preset.tools.at(1), "tool2_test");
        CHECK(!is_saved(PresetKind::FdmPrint, "print_test"));
        CHECK(!is_saved(PresetKind::FdmToolPrint, "tool1_test"));
    }

    SECTION("Unsaved changes of a disabled tool are not asked about")
    {
        REQUIRE_FALSE(selected_preset.is_tool_enabled(1));
        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Tool,
            1,
            "perimeters",
            [](auto& item) { item.set(5); }
        );
        new_names.at(PresetKind::FdmToolPrint) = {"tool1_test", ""};
        preset_interactor.save_user_tool_print_presets();

        check_user_preset(selected_preset.print, "print_test");
        check_user_preset(selected_preset.tools.at(0), "tool1_test");
        CHECK(preset_dialog_manager.unsaved_changes_dialog_calls == 0);
    }

    SECTION("Unsaved material changes are resolved once, after all the presets are saved")
    {
        const auto filament_density = [&]
        {
            return std::get<Slic3r::Domain::FilamentSettings>(
                       selected_preset.materials.front().values
            )
                .items.opt("filament_density")
                .get<double>();
        };
        const double modified_density = filament_density() + 1.0;
        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Filament,
            0,
            "filament_density",
            [modified_density](auto& item) { item.set(modified_density); }
        );

        preset_dialog_manager.operation = Slic3r::Biz::Preset::PresetDiffOperation::Transfer;
        preset_interactor.save_user_tool_print_presets();

        CHECK(preset_dialog_manager.unsaved_changes_dialog_calls == 1);
        CHECK(preset_dialog_manager.last_dialog_mode == UnsavedChangesDialogMode::DecisionRequired);
        check_user_preset(selected_preset.print, "print_test");
        check_user_preset(selected_preset.tools.at(0), "tool1_test");
        check_user_preset(selected_preset.tools.at(1), "tool2_test");
        CHECK(filament_density() == modified_density);
    }
}

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "Removing a user material preset selected in more slots replaces it in all of them", "[PresetInteractor][preset]")
{
    using Slic3r::Biz::Preset::UserPresetRemovalPlan;
    using Slic3r::Domain::Preset::PresetKind;

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    preset_dialog_manager.operation = Slic3r::Biz::Preset::PresetDiffOperation::Discard;

    // A CORE One with an MMU: a single tool with more material slots.
    const auto& printer_configs = workbench.preset_bundle().printer_configs;
    auto mmu_config    = printer_configs.at(find_printer_config_id("c1-default"));
    mmu_config.feeders = printer_configs.at(find_printer_config_id("xl-5t")).feeders;
    REQUIRE(!mmu_config.feeders.empty());
    REQUIRE(preset_interactor.select_external_printer_config(mmu_config).has_value());

    const auto& selected_preset = preset_interactor.selected_printer_preset();
    REQUIRE(selected_preset.materials.size() > 2);
    const std::vector<std::string> system_material_ids{
        selected_preset.materials.at(0).id,
        selected_preset.materials.at(1).id,
        selected_preset.materials.at(2).id
    };

    // The user material preset is selected in the slots 0 and 2.
    preset_interactor.save_user_preset(PresetKind::FdmMaterial, 0);
    REQUIRE(preset_interactor.is_user_preset_selected(PresetKind::FdmMaterial, 0));
    const std::string user_material_id = selected_preset.materials.at(0).id;
    preset_interactor.select_material_preset(2, user_material_id);
    REQUIRE(selected_preset.materials.at(2).id == user_material_id);
    REQUIRE(preset_interactor.is_user_preset_selected(PresetKind::FdmMaterial, 2));
    REQUIRE(selected_preset.materials.at(1).id == system_material_ids.at(1));

    const auto& hw_config = preset_interactor.current_printer_config();
    const fs::path user_preset_path = Slic3r::Biz::Preset::IO::preset_path(
        bundle_paths,
        PresetKind::FdmMaterial,
        preset_dialog_manager.new_name,
        hw_config.vendor_id,
        hw_config.repo_id
    );
    REQUIRE(fs::exists(user_preset_path));

    // The removal is planned for all the slots, whichever of them it is started from.
    const std::map<size_t, std::string> ids_to_select{
        {0, system_material_ids.at(0)},
        {2, system_material_ids.at(2)}
    };
    for (const size_t slot_index : {size_t{0}, size_t{2}}) {
        const UserPresetRemovalPlan plan =
            preset_interactor.user_preset_removal_plan(PresetKind::FdmMaterial, slot_index);
        CHECK(plan.is_removable());
        CHECK(plan.ids_to_select == ids_to_select);
    }

    SECTION("without unsaved changes")
    {
        REQUIRE(remove_user_preset(preset_interactor, PresetKind::FdmMaterial, 2));
        CHECK(preset_dialog_manager.unsaved_changes_dialog_calls == 0);
    }

    SECTION("with unsaved changes in both slots")
    {
        for (const size_t slot_index : {size_t{0}, size_t{2}}) {
            const double density =
                std::get<Slic3r::Domain::FilamentSettings>(
                    selected_preset.materials.at(slot_index).values
                )
                    .items.opt("filament_density")
                    .get<double>();
            preset_interactor.set_preset_value(
                Slic3r::Domain::FDMConfigLocation::Filament,
                slot_index,
                "filament_density",
                [density](auto& item) { item.set(density + 1.0); }
            );
        }
        REQUIRE(remove_user_preset(preset_interactor, PresetKind::FdmMaterial, 0));
        // One dialog resolves the unsaved changes of all the slots.
        CHECK(preset_dialog_manager.unsaved_changes_dialog_calls == 1);
        CHECK(preset_dialog_manager.last_dialog_mode == UnsavedChangesDialogMode::NoSave);
    }

    CHECK(!fs::exists(user_preset_path));
    for (size_t slot_index = 0; slot_index < system_material_ids.size(); ++slot_index) {
        INFO("slot " << slot_index);
        CHECK(selected_preset.materials.at(slot_index).id == system_material_ids.at(slot_index));
        CHECK(!preset_interactor.is_user_preset_selected(PresetKind::FdmMaterial, slot_index));
        CHECK(!find_by_name(
            preset_interactor.material_presets().at(slot_index).items(),
            preset_dialog_manager.new_name
        ));
    }
}

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "Switching to an SLA printer clears the sheet selection", "[PresetInteractor][preset]")
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();

    // The default printer is an FFF one with print sheets.
    REQUIRE(preset_interactor.selected_printer_preset().technology() == Slic3r::Domain::PrinterTechnology::FFF);
    REQUIRE(preset_interactor.sheet_items().items().size() > 0);
    REQUIRE(preset_interactor.sheet_items().selected_index() != Slic3r::Domain::INVALID_ID);

    const auto& printer_items = preset_interactor.printer_configs().items();
    const Slic3r::Biz::Preset::PresetItem* sla_printer = nullptr;
    for (size_t i = 0, n = printer_items.size(); i < n; ++i) {
        const auto& item = printer_items.at(i);
        const auto& hw_config = workbench.preset_bundle().printer_configs.at(item.hw_printer_config_id);
        if (hw_config.technology == Slic3r::Domain::PrinterTechnology::SLA) {
            sla_printer = &item;
            break;
        }
    }
    REQUIRE(sla_printer != nullptr);
    preset_interactor.select_printer_config(sla_printer->hw_printer_config_id);

    // SLA printers have no sheets, so nothing may stay selected (a view created now reads it).
    CHECK(preset_interactor.sheet_items().items().size() == 0);
    CHECK(preset_interactor.sheet_items().selected_index() == Slic3r::Domain::INVALID_ID);
}

namespace {
struct SlicingInputChangedCounter : Slic3r::Biz::ISlicingInputChangedListener
{
    void on_slicing_input_changed(const Slic3r::Domain::BedRef&) override { ++changed_calls; }
    void on_slicing_input_removed(const Slic3r::Domain::BedRef&) override {}

    size_t changed_calls{0};
};
} // namespace

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "Unsaved material changes are resolved after saving the print preset", "[PresetInteractor][preset]")
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto& selected_preset = preset_interactor.selected_printer_preset();
    REQUIRE(selected_preset.technology() == Slic3r::Domain::PrinterTechnology::FFF);
    REQUIRE(!selected_preset.materials.empty());

    const auto filament_density = [&]
    {
        return std::get<Slic3r::Domain::FilamentSettings>(selected_preset.materials.front().values)
            .items.opt("filament_density")
            .get<double>();
    };
    const std::string material_id = selected_preset.materials.front().id;
    const double original_density = filament_density();
    const double modified_density = original_density + 1.0;

    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [](auto& item) { item.set(2.0); }
    );

    SECTION("Without other modifications no dialog is shown")
    {
        preset_interactor.save_user_preset(Slic3r::Domain::Preset::PresetKind::FdmPrint, 0);
        CHECK(preset_dialog_manager.unsaved_changes_dialog_calls == 0);
    }

    SECTION("Material modifications are offered to the user")
    {
        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Filament,
            0,
            "filament_density",
            [modified_density](auto& item) { item.set(modified_density); }
        );

        // Registered after the modifications, so it counts only notifications of the save.
        SlicingInputChangedCounter slicing_input;
        preset_interactor.add_listener<Slic3r::Biz::ISlicingInputChangedListener>(&slicing_input);

        SECTION("Transfer keeps them")
        {
            preset_dialog_manager.operation = Slic3r::Biz::Preset::PresetDiffOperation::Transfer;
            preset_interactor.save_user_preset(Slic3r::Domain::Preset::PresetKind::FdmPrint, 0);

            CHECK(preset_dialog_manager.unsaved_changes_dialog_calls == 1);
            CHECK(
                preset_dialog_manager.last_dialog_mode
                == UnsavedChangesDialogMode::DecisionRequired
            );
            CHECK(selected_preset.print.name == preset_dialog_manager.new_name);
            CHECK(selected_preset.materials.front().id == material_id);
            CHECK(filament_density() == modified_density);
            CHECK(slicing_input.changed_calls > 0);
        }

        SECTION("Discard reverts them")
        {
            preset_dialog_manager.operation = Slic3r::Biz::Preset::PresetDiffOperation::Discard;
            preset_interactor.save_user_preset(Slic3r::Domain::Preset::PresetKind::FdmPrint, 0);

            CHECK(preset_dialog_manager.unsaved_changes_dialog_calls == 1);
            CHECK(selected_preset.print.name == preset_dialog_manager.new_name);
            CHECK(filament_density() == original_density);
            // The refill reverted the modifications, so the slicing has to get the new config.
            CHECK(slicing_input.changed_calls > 0);
        }

        preset_interactor.remove_listener<Slic3r::Biz::ISlicingInputChangedListener>(
            &slicing_input
        );
    }
}

namespace {

/** The file of the stored selection in a temporary directory, shared by the fixtures of a test. */
struct StoredSelectionFile
{
    using BundlePaths          = Slic3r::Biz::Preset::IO::BundlePaths;
    using PresetSelectionState = Slic3r::Biz::Preset::IO::PresetSelectionState;

    Tests::TestTempDir temp;
    /// Only the path of the stored selection is set.
    const BundlePaths paths{
        .last_selection_path = (temp.path() / "preset-last-selection.json").string()
    };

    /** @brief Returns the paths of a test preset bundle, which keeps its selection in the file. */
    BundlePaths bundle_paths() const
    {
        BundlePaths ret         = BundlePaths::make_test_runtime(Tests::get_datadir(), true);
        ret.last_selection_path = paths.last_selection_path;
        return ret;
    }

    /** @brief Returns the stored selection, which must exist. */
    PresetSelectionState stored_selection() const
    {
        const auto loaded = Slic3r::Biz::Preset::IO::load_last_selection_state(paths);
        INFO((loaded.has_value() ? "" : loaded.error()));
        REQUIRE(loaded.has_value());
        REQUIRE(loaded->has_value());
        return loaded->value();
    }

    /** @brief Tells whether there is no stored selection. */
    bool nothing_stored() const
    {
        const auto loaded = Slic3r::Biz::Preset::IO::load_last_selection_state(paths);
        REQUIRE(loaded.has_value());
        return !loaded->has_value();
    }

    /** @brief Stores @p state and checks that it can be loaded. */
    void store(const PresetSelectionState& state) const
    {
        Slic3r::Biz::Preset::IO::save_last_selection_state(paths, state);
        stored_selection();
    }
};

/**
 * A project interactor with a persistent last selection: it loads the stored selection with its
 * preset bundle and stores the selections of the user.
 */
struct StoredSelectionFixture : BaseProjectInteractorFixture
{
    const Slic3r::Biz::Preset::IO::BundlePaths bundle_paths;

    explicit StoredSelectionFixture(const StoredSelectionFile& file)
        : bundle_paths{file.bundle_paths()}
    {
        auto& preset_interactor = project_interactor.preset_interactor();
        preset_interactor.set_use_hw_config_short_name(false);
        preset_interactor.load_preset_bundle(bundle_paths);
        project_interactor.new_project();
    }

    ~StoredSelectionFixture() override { fs::remove_all(bundle_paths.user_bundle_path); }

    const Slic3r::Domain::Preset::HwPrinterConfig& new_project_printer_config()
    {
        return project_interactor.preset_interactor().current_printer_config();
    }

    size_t printer_config_count() { return workbench.preset_bundle().printer_configs.size(); }

    /** @brief Returns id of the printer config created from the template @p template_id. */
    std::string find_printer_config_id(const std::string& template_id)
    {
        for (const auto& [id, hw_config] : workbench.preset_bundle().printer_configs) {
            if (hw_config.template_id == template_id) {
                return id;
            }
        }
        FAIL("Printer config of template " << template_id << " not found");
        return {};
    }
};

/**
 * @brief Returns the printer config created from the template @p template_id and the number of
 * printer configs of the preset bundle.
 */
std::pair<Slic3r::Domain::Preset::HwPrinterConfig, size_t> bundle_printer_config(
    const std::string& template_id
)
{
    LoadedProjectInteractorFixture fixture;
    fixture.project_interactor.new_project();
    const auto& printer_configs = fixture.workbench.preset_bundle().printer_configs;
    return {
        printer_configs.at(fixture.find_printer_config_id(template_id)),
        printer_configs.size()
    };
}

} // namespace

TEST_CASE("Last selection is stored with every selection of the user", "[PresetInteractor][preset]")
{
    using Slic3r::Domain::Preset::PresetKind;

    const StoredSelectionFile file;
    StoredSelectionFixture fixture{file};
    auto& preset_interactor = fixture.project_interactor.preset_interactor();
    // Creating the project selected nothing on behalf of the user.
    REQUIRE(file.nothing_stored());

    const auto stored_hw_config = [&file] { return file.stored_selection().hw_config; };

    SECTION("Another printer configuration is selected")
    {
        preset_interactor
            .select_printer_config(fixture.find_printer_config_id("c1-hf0.6"), {}, true);
        CHECK(stored_hw_config().tools.at(0).id == "0.6HF");
    }

    SECTION("Tool of the selected printer configuration is changed")
    {
        preset_interactor
            .select_printer_config(fixture.find_printer_config_id("c1-default"), {}, true);
        REQUIRE(stored_hw_config().tools.at(0).id == "0.4HF");

        REQUIRE(preset_interactor.select_printer_tool_item(0, "0.6HF", true));
        CHECK(stored_hw_config().tools.at(0).id == "0.6HF");
    }

    SECTION("User preset is saved, then removed")
    {
        const std::string system_print_id = preset_interactor.selected_preset_ids().print_id;
        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Print,
            0,
            "brim_width",
            [](auto& p) { p.set(2.0); }
        );
        preset_interactor.save_user_preset(PresetKind::FdmPrint, 0);
        REQUIRE(preset_interactor.is_user_preset_selected(PresetKind::FdmPrint, 0));
        const std::string user_print_id = preset_interactor.selected_preset_ids().print_id;
        REQUIRE(user_print_id != system_print_id);
        CHECK(file.stored_selection().print_id == user_print_id);

        REQUIRE(remove_user_preset(preset_interactor, PresetKind::FdmPrint, 0));
        REQUIRE(preset_interactor.selected_preset_ids().print_id == system_print_id);
        CHECK(file.stored_selection().print_id == system_print_id);
    }

    SECTION("Selections not made by the user do not count")
    {
        preset_interactor.select_printer_config(fixture.find_printer_config_id("c1-hf0.6"));
        preset_interactor.select_print_preset(preset_interactor.selected_preset_ids().print_id);
        CHECK(file.nothing_stored());

        preset_interactor
            .select_printer_config(fixture.find_printer_config_id("c1-hf0.6"), {}, true);
        preset_interactor.select_printer_config(fixture.find_printer_config_id("c1-default"));
        REQUIRE(preset_interactor.current_printer_config().template_id == "c1-default");
        CHECK(stored_hw_config().tools.at(0).id == "0.6HF");

        // A new project gets the last selection of the user, not the current one.
        fixture.project_interactor.new_project();
        CHECK(preset_interactor.current_printer_config().template_id == "c1-hf0.6");
        CHECK(stored_hw_config().tools.at(0).id == "0.6HF");
    }
}

TEST_CASE("New project gets the last selected presets", "[PresetInteractor][preset]")
{
    using Slic3r::Biz::Preset::SelectedPresetIds;

    const StoredSelectionFile file;

    // Returns id of the first item of the list, which is not the selected one.
    const auto other_id = [](const auto& list)
    {
        const auto& items = list.items();
        REQUIRE(items.size() > 1);
        return items.at(list.selected_index() == 0 ? 1 : 0).id;
    };

    SelectedPresetIds default_ids;
    SelectedPresetIds selected_ids;
    {
        StoredSelectionFixture fixture{file};
        auto& preset_interactor = fixture.project_interactor.preset_interactor();
        preset_interactor.select_printer_config(fixture.find_printer_config_id("c1-default"));
        REQUIRE(fixture.new_project_printer_config().template_id == "c1-default");
        default_ids = preset_interactor.selected_preset_ids();

        preset_interactor.select_print_preset(other_id(preset_interactor.print_presets()), true);
        preset_interactor.select_material_preset(
            0,
            other_id(preset_interactor.material_presets().at(0)),
            true
        );
        selected_ids = preset_interactor.selected_preset_ids();
        REQUIRE(selected_ids.print_id != default_ids.print_id);
        REQUIRE(selected_ids.material_ids.at(0) != default_ids.material_ids.at(0));
    }

    SECTION("All of them, when the preset bundle has them")
    {
        StoredSelectionFixture fixture{file};
        const auto ids = fixture.project_interactor.preset_interactor().selected_preset_ids();
        CHECK(ids.printer_id == selected_ids.printer_id);
        CHECK(ids.print_id == selected_ids.print_id);
        CHECK(ids.tool_ids == selected_ids.tool_ids);
        CHECK(ids.material_ids == selected_ids.material_ids);
    }

    SECTION("Default ones instead of those the preset bundle does not have")
    {
        auto state = file.stored_selection();
        state.printer_id   = "unknown-printer";
        state.print_id     = "unknown-print";
        state.tool_ids     = {};
        state.material_ids = {"unknown-material", "unknown-material"};
        file.store(state);

        StoredSelectionFixture fixture{file};
        CHECK(fixture.new_project_printer_config().template_id == "c1-default");
        const auto ids = fixture.project_interactor.preset_interactor().selected_preset_ids();
        CHECK(ids.printer_id == default_ids.printer_id);
        CHECK(ids.print_id == default_ids.print_id);
        CHECK(ids.tool_ids == default_ids.tool_ids);
        CHECK(ids.material_ids == default_ids.material_ids);
    }

    SECTION("Only the available ones")
    {
        auto state = file.stored_selection();
        state.print_id = "unknown-print";
        file.store(state);

        StoredSelectionFixture fixture{file};
        const auto ids = fixture.project_interactor.preset_interactor().selected_preset_ids();
        CHECK(ids.printer_id == selected_ids.printer_id);
        CHECK(ids.print_id == default_ids.print_id);
        CHECK(ids.material_ids == selected_ids.material_ids);
    }
}

TEST_CASE("New project gets the last enabled extruders", "[PresetInteractor][preset]")
{
    const StoredSelectionFile file;

    const auto selected_preset =
        [](StoredSelectionFixture& fixture) -> const Slic3r::Domain::Preset::SelectedPreset&
    { return fixture.project_interactor.preset_interactor().selected_printer_preset(); };

    // Stores a two-tool printer with the nozzle 0.4 HF and another one of the given diameter:
    // 0.6 shares some print presets with it, 0.8 none.
    const auto store_two_nozzle_printer =
        [&file](double other_diameter, const std::vector<bool>& enabled_extruders)
    {
        auto hw_config = bundle_printer_config("c1-default").first;
        auto other     = bundle_printer_config("c1-hf0.6").first.tools.at(0);
        REQUIRE(hw_config.tools.at(0).id == "0.4HF");
        other.id                          = fmt::format("{}HF", other_diameter);
        other.name                        = fmt::format("{} HF", other_diameter);
        other.features["nozzle_diameter"] = Slic3r::Domain::Preset::FeatureValue{other_diameter};
        hw_config.id                      = "two-nozzles";
        hw_config.tool_count              = 2;
        hw_config.tools.push_back(other);
        file.store({.hw_config = hw_config, .enabled_extruders = enabled_extruders});
    };

    SECTION("Set by the user, in this run and in the next one")
    {
        std::vector<bool> enabled;
        {
            StoredSelectionFixture fixture{file};
            auto& preset_interactor = fixture.project_interactor.preset_interactor();
            const auto& configs     = fixture.workbench.preset_bundle().printer_configs;
            const auto multi_slot   = std::ranges::find_if(
                configs,
                [&](const auto& item)
                {
                    return item.second.material_slot_count() > 2
                        && !std::ranges::empty(preset_interactor.get_printer_presets(item.first));
                }
            );
            REQUIRE(multi_slot != configs.end());
            preset_interactor.select_printer_config(multi_slot->first, {}, true);
            REQUIRE(file.stored_selection().enabled_extruders.empty());

            enabled.resize(multi_slot->second.material_slot_count());
            enabled.at(1) = true;
            enabled.at(2) = true;
            preset_interactor.set_enabled_extruders(enabled);
            CHECK(file.stored_selection().enabled_extruders == enabled);

            fixture.project_interactor.new_project();
            CHECK(selected_preset(fixture).enabled_extruders == enabled);
        }

        StoredSelectionFixture fixture{file};
        CHECK(selected_preset(fixture).enabled_extruders == enabled);
    }

    SECTION("Print preset is one which all of them can use")
    {
        store_two_nozzle_printer(0.6, {true, true});

        StoredSelectionFixture fixture{file};
        const auto& selected = selected_preset(fixture);
        REQUIRE(selected.hw_config.tools.size() == 2);
        CHECK(selected.enabled_extruders == std::vector<bool>{true, true});
        CHECK(selected.has_tool_print_preset(0));
        CHECK(selected.has_tool_print_preset(1));
    }

    SECTION("Only those which share a print preset")
    {
        store_two_nozzle_printer(0.8, {true, true});

        StoredSelectionFixture fixture{file};
        const auto& selected = selected_preset(fixture);
        REQUIRE(selected.hw_config.tools.size() == 2);
        CHECK(selected.enabled_extruders == std::vector<bool>{true, false});
        CHECK(selected.has_tool_print_preset(0));
    }

    SECTION("As many as the printer has")
    {
        store_two_nozzle_printer(0.6, {false, true, true, true});

        StoredSelectionFixture fixture{file};
        CHECK(selected_preset(fixture).enabled_extruders == std::vector<bool>{false, true});
    }

    SECTION("The first one when none is stored as enabled")
    {
        store_two_nozzle_printer(0.6, {false, false});

        StoredSelectionFixture fixture{file};
        CHECK(selected_preset(fixture).is_extruder_enabled(0));
        CHECK_FALSE(selected_preset(fixture).is_extruder_enabled(1));
    }
}

TEST_CASE("New project gets the last selected printer configuration", "[PresetInteractor][preset]")
{
    const StoredSelectionFile file;
    // The default printer config comes from the template "c1-default".
    const std::string default_template_id{"c1-default"};
    const std::string stored_template_id{"c1-hf0.6"};

    SECTION("Nothing stored: the default one")
    {
        StoredSelectionFixture fixture{file};
        CHECK(fixture.new_project_printer_config().template_id == default_template_id);
    }

    SECTION("Configuration equal to one of the preset bundle: that one, nothing is added")
    {
        const auto [stored, config_count] = bundle_printer_config(stored_template_id);
        file.store({.hw_config = stored});

        StoredSelectionFixture fixture{file};
        const auto& selected = fixture.new_project_printer_config();
        CHECK(selected.template_id == stored.template_id);
        CHECK(selected.name == stored.name);
        CHECK(selected.has_same_values(stored));
        CHECK(fixture.printer_config_count() == config_count);
    }

    SECTION("Configuration unknown to the preset bundle: added to it")
    {
        auto [stored, config_count] = bundle_printer_config(stored_template_id);
        const std::string name       = stored.name;
        const std::string short_name = stored.short_name;
        REQUIRE(name != short_name);
        // Differs from every configuration of the bundle, with no effect on its presets.
        stored.id               = "stored-printer-config";
        stored.tools.at(0).name = "Stored tool";
        // The names are not taken over from the stored configuration.
        stored.name       = "Stored CORE One";
        stored.short_name = "Stored CORE One";
        file.store({.hw_config = stored});

        StoredSelectionFixture fixture{file};
        const auto& selected = fixture.new_project_printer_config();
        CHECK(selected.id == "stored-printer-config");
        CHECK(selected.name == name);
        CHECK(selected.short_name == short_name);
        CHECK(selected.tools.at(0).name == "Stored tool");
        CHECK(fixture.printer_config_count() == config_count + 1);
    }

    SECTION("Loaded selection is not stored back, until the user makes a selection")
    {
        const auto loaded_template_id = [&file]
        {
            return file.stored_selection().hw_config.template_id;
        };

        const auto another = bundle_printer_config(default_template_id).first;
        file.store({.hw_config = bundle_printer_config(stored_template_id).first});
        StoredSelectionFixture fixture{file};
        auto& preset_interactor = fixture.project_interactor.preset_interactor();
        REQUIRE(fixture.new_project_printer_config().template_id == stored_template_id);

        // Another selection gets stored meanwhile. It stays, whatever happens without the user.
        file.store({.hw_config = another});
        fixture.project_interactor.new_project();
        preset_interactor.select_print_preset(preset_interactor.selected_preset_ids().print_id);
        CHECK(loaded_template_id() == default_template_id);

        preset_interactor
            .select_print_preset(preset_interactor.selected_preset_ids().print_id, true);
        CHECK(loaded_template_id() == stored_template_id);
    }

    SECTION("Configuration not usable with the preset bundle: the default one")
    {
        file.store({.hw_config = Slic3r::Domain::Preset::HwPrinterConfig{
            .id         = "stored-printer-config",
            .printer_id = "unknown-printer",
            .vendor_id  = "UnknownVendor",
            .name       = "Unknown printer",
            .technology = Slic3r::Domain::PrinterTechnology::FFF,
            .tool_count = 0,
        }});

        StoredSelectionFixture fixture{file};
        CHECK(fixture.new_project_printer_config().template_id == default_template_id);
        CHECK_FALSE(
            fixture.workbench.preset_bundle().printer_configs.contains("stored-printer-config")
        );
    }
}
