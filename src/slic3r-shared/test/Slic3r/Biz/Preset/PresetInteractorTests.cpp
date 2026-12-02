#include <optional>

#include <catch2/catch_test_macros.hpp>
#include <boost/filesystem/path.hpp>
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/TestData.hpp"

#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/Preset/PresetSelectionCheck.hpp"
#include "Slic3r/Biz/Preset/IO/PresetSaver.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"
#include "ProjectInteractorFixtures.hpp"

template <typename T>
void update_diff(
    Slic3r::Biz::Preset::PresetsSwitchStates& ret,
    Slic3r::Biz::Preset::PresetDiffOperation operation,
    std::optional<std::string> new_name,
    const T& original,
    const T& selected,
    const std::function<const Slic3r::Domain::ConfigBox&(const T&)>& getter,
    Slic3r::Domain::Preset::PresetKind kind,
    std::optional<size_t> slot = std::nullopt
)
{
    auto diff = getter(selected).diff_keys(getter(original));
    for (const auto& key : diff) {
        Slic3r::Biz::Preset::PresetSwitchState dest{
            .operation       = operation,
            .new_preset_name = new_name
        };
        const auto it = getter(selected).find(key);
        if (it.is_override) {
            dest.overrides.insert({key, it.item->value()});
        } else {
            dest.items.insert({key, it.item->value()});
        }
        ret.emplace(Slic3r::Biz::Preset::PresetSwitchKindId{kind, slot}, std::move(dest));
    }
}

class TestPresetDialogManager : public Slic3r::Biz::Preset::IPresetDialogManager
{
public:
    PresetsSwitchStates show_unsaved_changes_dialog(
        const std::string& dialog_name,
        const Slic3r::Domain::ConfigPack& config_original,
        const Slic3r::Domain::ConfigPack& config_selected,
        Slic3r::Domain::ConfigPack* config_new_selected,
        const Slic3r::Biz::Preset::PresetSelectionNames& preset_names,
        const Slic3r::Biz::Preset::PresetSelectionNames& preset_names_new,
        const Slic3r::Biz::Preset::PresetInteractor& preset_interactor,
        bool new_printer_has_multiple_extruders = false,
        bool can_cancel                         = true,
        bool can_save                           = true
    ) override
    {
        ++unsaved_changes_dialog_calls;
        last_dialog_can_cancel = can_cancel;
        last_dialog_can_save = can_save;
        PresetsSwitchStates ret;
        std::visit(
            Slic3r::Domain::overloaded{
                [&](const Slic3r::Domain::ConfigPackFDM& original)
                {
                    const auto& selected = std::get<Slic3r::Domain::ConfigPackFDM>(config_selected);
                    update_diff<Slic3r::Domain::ConfigPackFDM>(
                        ret,
                        operation,
                        new_name,
                        original,
                        selected,
                        [](const auto& p) -> const Slic3r::Domain::ConfigBox& { return p.printer; },
                        Slic3r::Domain::Preset::PresetKind::FdmPrinter
                    );
                    update_diff<Slic3r::Domain::ConfigPackFDM>(
                        ret,
                        operation,
                        new_name,
                        original,
                        selected,
                        [](const auto& p) -> const Slic3r::Domain::ConfigBox& { return p.print; },
                        Slic3r::Domain::Preset::PresetKind::FdmPrint
                    );
                    for (size_t i = 0; i < original.tool.size(); i++) {
                        update_diff<Slic3r::Domain::ConfigPackFDM>(
                            ret,
                            operation,
                            new_name,
                            original,
                            selected,
                            [&](const auto& p) -> const Slic3r::Domain::ConfigBox&
                            { return p.tool[i]; },
                            Slic3r::Domain::Preset::PresetKind::FdmToolPrint, i
                        );
                        update_diff<Slic3r::Domain::ConfigPackFDM>(
                            ret,
                            operation,
                            new_name,
                            original,
                            selected,
                            [&](const auto& p) -> const Slic3r::Domain::ConfigBox&
                            { return p.filament[i]; },
                            Slic3r::Domain::Preset::PresetKind::FdmMaterial, i
                        );
                    }
                },
                [&](const Slic3r::Domain::ConfigPackSLA& original)
                {
                    const auto& selected = std::get<Slic3r::Domain::ConfigPackSLA>(config_selected);
                    update_diff<Slic3r::Domain::ConfigPackSLA>(
                        ret,
                        operation,
                        new_name,
                        original,
                        selected,
                        [](const auto& p) -> const Slic3r::Domain::ConfigBox&
                        { return p.sla_printer_settings; },
                        Slic3r::Domain::Preset::PresetKind::SlaPrinter
                    );
                    update_diff<Slic3r::Domain::ConfigPackSLA>(
                        ret,
                        operation,
                        new_name,
                        original,
                        selected,
                        [](const auto& p) -> const Slic3r::Domain::ConfigBox&
                        { return p.sla_print_settings; },
                        Slic3r::Domain::Preset::PresetKind::SlaPrint
                    );
                    update_diff<Slic3r::Domain::ConfigPackSLA>(
                        ret,
                        operation,
                        new_name,
                        original,
                        selected,
                        [](const auto& p) -> const Slic3r::Domain::ConfigBox&
                        { return p.sla_material_settings; },
                        Slic3r::Domain::Preset::PresetKind::SlaMaterial
                    );
                }
            },
            config_original
        );
        return ret;
    }

    std::string show_save_dialog(
        Slic3r::Domain::Preset::PresetKind kind,
        const std::string& original_name,
        const Slic3r::Biz::Preset::PresetInteractor& preset_interactor
    ) override
    {
        return new_name;
    }

    NamesPerKindMap show_save_print_tool_dialog (
        const NamesPerKindMap& original_names_per_kind,
        const Slic3r::Biz::Preset::PresetInteractor& preset_interactor
    ) override
    {
        return new_print_tool_names;
    }

    Slic3r::Biz::Preset::PresetDiffOperation operation = Slic3r::Biz::Preset::PresetDiffOperation::Save;
    size_t unsaved_changes_dialog_calls{0};
    bool last_dialog_can_cancel{true};
    bool last_dialog_can_save{true};
    std::string new_name{"test"};
    NamesPerKindMap new_print_tool_names = {
        {Slic3r::Domain::Preset::PresetKind::FdmPrint, {"print_test"}},
        {Slic3r::Domain::Preset::PresetKind::FdmToolPrint, {"tool1_test", "tool2_test"}}
    };
};



struct BaseProjectInteractorFixture
{
    Slic3r::Domain::Workbench workbench;
    Slic3r::App::Platform::StdMainThreadDispatcher main_thread_dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{main_thread_dispatcher};
    Tests::JobManagerScope job_manager_scope{main_thread_dispatcher};
    Slic3r::Test::MockThumbnailImageGenerator thumbnail_image_generator;
    Slic3r::Biz::ProjectInteractor project_interactor{workbench, main_thread_dispatcher, thumbnail_image_generator};
    TestPresetDialogManager preset_dialog_manager;

    BaseProjectInteractorFixture()
    {
        project_interactor.preset_interactor().set_dialog_manager(&preset_dialog_manager);
    }

    virtual ~BaseProjectInteractorFixture()
    {
        main_thread_dispatcher.close();
    }
};

struct LoadedProjectInteractorFixture : BaseProjectInteractorFixture
{
    const Slic3r::Biz::Preset::IO::BundlePaths bundle_paths{
        Slic3r::Biz::Preset::IO::BundlePaths::make_test_runtime(Tests::get_datadir())
    };

    LoadedProjectInteractorFixture()
    {
        auto& preset_interactor = project_interactor.preset_interactor();
        preset_interactor.set_use_hw_config_short_name(false);
        preset_interactor.load_preset_bundle(bundle_paths);
    }

    ~LoadedProjectInteractorFixture() override
    {
        fs::remove_all(bundle_paths.user_bundle_path);
    }
};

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
        CHECK(!preset_dialog_manager.last_dialog_can_save);
        // The removal can still be canceled.
        CHECK(preset_dialog_manager.last_dialog_can_cancel);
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
    CHECK(!preset_dialog_manager.last_dialog_can_save);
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
            CHECK_FALSE(preset_dialog_manager.last_dialog_can_cancel);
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
