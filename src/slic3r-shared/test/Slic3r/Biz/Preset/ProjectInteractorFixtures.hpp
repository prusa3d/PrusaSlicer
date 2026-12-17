#pragma once

#include <optional>

#include <catch2/catch_test_macros.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/TestData.hpp"

#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/Preset/IO/PresetSaver.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"

namespace fs = boost::filesystem;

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
        bool new_printer_has_multiple_extruders,
        Slic3r::Biz::Preset::UnsavedChangesDialogMode mode
    ) override
    {
        ++unsaved_changes_dialog_calls;
        last_dialog_mode = mode;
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
    Slic3r::Biz::Preset::UnsavedChangesDialogMode last_dialog_mode{
        Slic3r::Biz::Preset::UnsavedChangesDialogMode::Full
    };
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

    /** @brief Returns id of the printer config created from the template @p template_id. */
    std::string find_printer_config_id(const std::string& template_id)
    {
        const auto& printer_items =
            project_interactor.preset_interactor().printer_configs().items();
        std::string available;
        for (size_t i = 0, n = printer_items.size(); i < n; ++i) {
            const std::string& id = printer_items.at(i).hw_printer_config_id;
            const auto& hw_config = workbench.preset_bundle().printer_configs.at(id);
            if (hw_config.template_id == template_id) {
                return id;
            }
            available +=
                "\n  " + hw_config.name + " (" + hw_config.template_id.value_or("none") + ")";
        }
        FAIL("Printer config of template " << template_id << " not found in:" << available);
        return {};
    }

    /** @brief Selects the printer config @p hw_config_id. */
    void select_printer_config(
        const std::string& hw_config_id,
        const Slic3r::Biz::Preset::PreferredMaterialTypes& material_types = {}
    )
    {
        auto& preset_interactor = project_interactor.preset_interactor();
        preset_interactor.select_printer_config(hw_config_id, material_types);
        REQUIRE(preset_interactor.current_printer_config().id == hw_config_id);
    }

    /** @brief Material types as reported by Connect, with @p type in slot @p slot_index. */
    Slic3r::Biz::Preset::PreferredMaterialTypes connect_material_types(
        const std::string& hw_config_id,
        size_t slot_index,
        const std::string& type
    ) const
    {
        const size_t slot_count =
            workbench.preset_bundle().printer_configs.at(hw_config_id).material_slot_count();
        Slic3r::Biz::Preset::PreferredMaterialTypes material_types(slot_count);
        material_types.at(slot_index) = type;
        return material_types;
    }
};
