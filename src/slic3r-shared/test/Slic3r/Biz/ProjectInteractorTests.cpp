#include <iostream>
#include <catch2/catch_test_macros.hpp>
#include <catch2/trompeloeil.hpp>

#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/IProjectsChangedListener.hpp"
#include "Slic3r/Biz/IMessageDialogProvider.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/SecretStoreDummy.hpp"
#include "Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp"
#include "Slic3r/Biz/Connect/ConnectMessageHandler.hpp"
#include "Slic3r/Biz/Preset/HwConfigEvaluator.hpp"
#include "Slic3r/Biz/Preset/PrinterPresetSelector.hpp"
#include "Slic3r/Biz/JsonValueJson.hpp"
#include "Slic3r/Biz/Network/MockHttp.hpp"
#include "Slic3r/Biz/Network/MockHttpFactory.hpp"

#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"

#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Directories.hpp"

#include <chrono>
#include <thread>

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/filesystem.hpp>

#include <nlohmann/json.hpp>

using Slic3r::Biz::IProjectsChangedListener;
using Slic3r::Biz::Platform::PlatformServices;
using Slic3r::Biz::Platform::JobManager::JobManager;
using Slic3r::Domain::Project;
using Slic3r::Domain::SelectionId;

namespace fs = boost::filesystem;

namespace Slic3r::Biz::Mock {

struct SelectedProjectChangedListener : public ISelectedProjectChangedListener
{
    MAKE_MOCK1(on_selected_project_changed, void(Domain::SelectionId));
};

struct SelectedConfigContainerChangedListener : public ISelectedConfigContainerChangedListener
{
    MAKE_MOCK2(
        on_selected_config_container_changed,
        void(Domain::SelectionId, Domain::SelectionId)
    );
};

struct SelectedBedInstancesChangedListener : public ISelectedBedInstancesChangedListener
{
    MAKE_MOCK2(
        on_selected_bed_instances_changed,
        void(Domain::SelectionId project_id, const Scene::BedSelection& selection)
    );
};
} // namespace Slic3r::Biz::Mock

void outp()
{
    std::cout << std::endl;
}

template <typename T, typename... ArgsT>
void outp(const T& arg, const ArgsT&... args)
{
    std::cout << arg;
    outp(args...);
}

struct ProjectInteractorFixture
{
    ProjectInteractorFixture()
    {
        using namespace Slic3r::Biz;
        namespace fs = boost::filesystem;

        boost::nowide::nowide_filesystem();

        Platform::PlatformServices::instance().set_secret_store(std::move(store_dummy));
        Platform::PlatformServices::instance().set_app_instance_message_handler(
            AppInstance::create_app_instance_message_handler(dispatcher)
        );
        PlatformServices::instance().set_job_manager(std::make_unique<JobManager>(dispatcher));

        Slic3r::set_data_dir(Tests::get_datadir().string());

        auto data_dir = Tests::get_datadir();

        project_interactor = std::make_unique<Slic3r::Biz::ProjectInteractor>(
            workbench,
            dispatcher,
            thumbnail_image_generator
        );
        project_interactor->preset_interactor().load_preset_bundle(
            Preset::IO::BundlePaths::make_test_runtime(data_dir)
        );
    }

    ~ProjectInteractorFixture()
    {
        // Queue must be clear before ProjectInteractor can be destroyed.
        dispatcher.close();

        project_interactor.reset();

        PlatformServices::instance().set_app_instance_message_handler(nullptr);
        PlatformServices::instance().set_job_manager(nullptr);
    }

    std::unique_ptr<Slic3r::Biz::SecretStoreDummy> store_dummy =
        std::make_unique<Slic3r::Biz::SecretStoreDummy>();
    Slic3r::App::Platform::StdMainThreadDispatcher dispatcher;
    Slic3r::App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    Slic3r::Domain::Workbench workbench;
    std::unique_ptr<Slic3r::Biz::ProjectInteractor> project_interactor;
};

TEST_CASE_METHOD(ProjectInteractorFixture, "Project Interactor Listeners", "[ProjectInteractor]")
{
    using namespace Slic3r::Biz;
    using namespace trompeloeil;

    Mock::SelectedProjectChangedListener selected_project_changed_listener;
    Mock::SelectedConfigContainerChangedListener selected_config_container_listener;
    project_interactor->add_listener<ISelectedProjectChangedListener>(
        &selected_project_changed_listener
    );
    project_interactor->add_listener<ISelectedConfigContainerChangedListener>(
        &selected_config_container_listener
    );

    Scene::SceneInteractor& scene_interactor = project_interactor->scene_interactor();
    Mock::SelectedBedInstancesChangedListener selected_bed_instances_changed_listener;
    scene_interactor.add_listener<ISelectedBedInstancesChangedListener>(
        &selected_bed_instances_changed_listener
    );

    const auto is_selection_valid{[](const Scene::BedSelection& selection)
                                  {
                                      const auto bed_ref{selection.last_selected_bed()};
                                      return bed_ref.config_container_id > 0
                                          && bed_ref.instance_id > 0;
                                  }};

    {
        REQUIRE_CALL(selected_project_changed_listener, on_selected_project_changed(0));
        REQUIRE_CALL(
            selected_config_container_listener,
            on_selected_config_container_changed(0, gt(0))
        );
        REQUIRE_CALL(
            selected_bed_instances_changed_listener,
            on_selected_bed_instances_changed(0, _)
        )
            .WITH(is_selection_valid(_2))
            .TIMES(AT_LEAST(1));
        project_interactor->new_project();
    }

    {
        REQUIRE_CALL(selected_project_changed_listener, on_selected_project_changed(1));
        REQUIRE_CALL(
            selected_config_container_listener,
            on_selected_config_container_changed(1, gt(0))
        )
            .SIDE_EFFECT(
                auto capStr =
                    std::string("selected_config_container( cc: ") + std::to_string(_2) + " )";
                UNSCOPED_INFO(capStr);
            );
        REQUIRE_CALL(
            selected_bed_instances_changed_listener,
            on_selected_bed_instances_changed(1, _)
        )
            .WITH(is_selection_valid(_2))
            .TIMES(AT_LEAST(1))
            .SIDE_EFFECT(
                auto capStr = std::string("selected_bed_instance( cc: ")
                    + std::to_string(_2.last_selected_bed().config_container_id)
                    + " )";
                UNSCOPED_INFO(capStr);
            );
        project_interactor->new_project();
    }

    {
        REQUIRE_CALL(selected_project_changed_listener, on_selected_project_changed(0))
            .SIDE_EFFECT(
                auto capStr = std::string("selected_project: ") + std::to_string(_1);
                UNSCOPED_INFO(capStr);
            );
        // TODO: this is temporary behavior, will be removed
        REQUIRE_CALL(
            selected_config_container_listener,
            on_selected_config_container_changed(0, gt(0))
        )
            .SIDE_EFFECT(
                auto capStr =
                    std::string("selected_config_container( cc: ") + std::to_string(_2) + " )";
                UNSCOPED_INFO(capStr);
            );
        // on_selected_bed_instances_changed is not called as it is selected during new_project()
        project_interactor->select_project(0);
    }
}

TEST_CASE_METHOD(
    ProjectInteractorFixture,
    "Project Interactor Config Container",
    "[ProjectInteractor]"
)
{
    project_interactor->new_project();
    const auto& p0 = project_interactor->selected_project();

    REQUIRE(p0.config_containers().size() == 1);
    const auto& cc0   = *p0.config_containers().at(0);
    const auto cc0_id = cc0.id().id;
    REQUIRE(project_interactor->selected_config_container_id() == cc0_id);

    const auto cc1_id = project_interactor->add_config_container();
    REQUIRE(project_interactor->selected_config_container_id() == cc1_id);

    project_interactor->select_config_container(cc0_id);
    REQUIRE(project_interactor->selected_config_container_id() == cc0_id);

    project_interactor->remove_config_container(cc0_id);
    REQUIRE(project_interactor->selected_config_container_id() == cc1_id);
    REQUIRE(p0.config_containers().size() == 1);

    const auto& cc2_id = project_interactor->add_config_container();
    REQUIRE(project_interactor->selected_config_container_id() == cc2_id);
    REQUIRE(p0.config_containers().size() == 2);

    const auto& p1_id = project_interactor->new_project();
}

namespace {

struct ProjectLoadResultCapture final : public IProjectsChangedListener
{
    bool project_loaded{false};
    bool load_failed{false};
    SelectionId loaded_project_id{0};

    void on_project_loaded(SelectionId project_id) override
    {
        project_loaded    = true;
        loaded_project_id = project_id;
    }

    void on_project_load_failed(const std::string&) override
    {
        load_failed = true;
    }
};

boost::filesystem::path write_empty_project_3mf(const boost::filesystem::path& directory)
{
    const fs::path empty_3mf_path = directory / "empty_project.3mf";
    const Project empty_project;
    Slic3r::store_3mf(empty_3mf_path.string(), empty_project);

    return empty_3mf_path;
}

} // namespace

TEST_CASE_METHOD(
    ProjectInteractorFixture,
    "Load project reports failure for a 3MF without a loadable project",
    "[ProjectInteractor]"
)
{
    const fs::path temp_dir =
        fs::temp_directory_path() / fs::unique_path("slic3r-pi-test-%%%%-%%%%");
    fs::create_directories(temp_dir);

    const fs::path empty_3mf_path = write_empty_project_3mf(temp_dir);
    REQUIRE(fs::exists(empty_3mf_path));

    ProjectLoadResultCapture load_result_capture;
    project_interactor->add_listener<IProjectsChangedListener>(&load_result_capture);
    project_interactor->load_project(empty_3mf_path);

    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!load_result_capture.project_loaded
           && !load_result_capture.load_failed
           && std::chrono::steady_clock::now() < deadline)
    {
        dispatcher.dispatch_enqueued();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    project_interactor->remove_listener<IProjectsChangedListener>(&load_result_capture);

    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);

    CHECK_FALSE(load_result_capture.project_loaded);
    REQUIRE(load_result_capture.load_failed);
}

namespace {

using Slic3r::Biz::PhysicalPrinter::FileSystemExport;
using Slic3r::Biz::PhysicalPrinter::PhysicalPrinterConfig;
using Slic3r::Biz::PhysicalPrinter::PhysicalPrinterInteractor;

struct PhysicalPrinterFromProjectFixture : public ProjectInteractorFixture
{
    PhysicalPrinterFromProjectFixture()
    {
        fs::create_directories(temp_dir);
        project_interactor->new_project();
    }

    ~PhysicalPrinterFromProjectFixture()
    {
        for (const std::string& uuid : stored_uuids) {
            physical_printers().remove_uuid(uuid);
        }
        boost::system::error_code cleanup_error;
        fs::remove_all(temp_dir, cleanup_error);
    }

    PhysicalPrinterInteractor& physical_printers()
    {
        return project_interactor->physical_printer_interactor();
    }

    Slic3r::Domain::ConfigContainer& selected_config_container()
    {
        return *workbench.project(project_interactor->selected_project_id())
                    .find_config_container(project_interactor->selected_config_container_id());
    }

    const Slic3r::Domain::Preset::HwPrinterConfig& current_hw_config()
    {
        return project_interactor->preset_interactor().current_printer_config();
    }

    std::string create_stored_printer(
        const std::string& name,
        const Slic3r::Domain::Preset::HwPrinterConfig& hw_config
    )
    {
        PhysicalPrinterConfig printer;
        printer.payload   = FileSystemExport{false};
        printer.name      = name;
        printer.hw_config = hw_config;
        stored_uuids.push_back(physical_printers().save_physical_printer(printer));
        physical_printers().select_uuid(stored_uuids.back());
        return stored_uuids.back();
    }

    Slic3r::Domain::Preset::HwSheetConfig other_sheet()
    {
        const Slic3r::Domain::Preset::HwPrinterConfig& hw_config = current_hw_config();
        const auto items = project_interactor->preset_interactor().get_sheet_items(hw_config);
        REQUIRE(items.sheet_defs.size() > 1);
        return Slic3r::Biz::Preset::from_def(
            workbench.preset_bundle().vendor_bundles.at(hw_config.vendor_id).vendor_data,
            items.sheet_defs[items.selected_sheet == 0 ? 1 : 0]
        );
    }

    fs::path store_selected_project()
    {
        const fs::path path = temp_dir / fs::unique_path("project-%%%%-%%%%.3mf");
        Slic3r::store_3mf(
            path.string(),
            workbench.project(project_interactor->selected_project_id())
        );
        return path;
    }

    SelectionId load(const fs::path& path)
    {
        ProjectLoadResultCapture load_result_capture;
        project_interactor->add_listener<IProjectsChangedListener>(&load_result_capture);
        project_interactor->load_project(path);

        const std::chrono::steady_clock::time_point deadline =
            std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!load_result_capture.project_loaded
               && !load_result_capture.load_failed
               && std::chrono::steady_clock::now() < deadline)
        {
            dispatcher.dispatch_enqueued();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        project_interactor->remove_listener<IProjectsChangedListener>(&load_result_capture);

        REQUIRE(load_result_capture.project_loaded);
        return load_result_capture.loaded_project_id;
    }

    size_t runtime_printer_count()
    {
        const auto& list = physical_printers().observable_list();
        size_t count     = 0;
        for (size_t i = 0; i < list.size(); ++i) {
            count += list.at(i).is_runtime ? 1 : 0;
        }
        return count;
    }

    const fs::path temp_dir =
        fs::temp_directory_path() / fs::unique_path("slic3r-pp-test-%%%%-%%%%");
    std::vector<std::string> stored_uuids;
};

struct MaterialChoiceDialog : Slic3r::Biz::IMessageDialogProvider
{
    bool keep_3mf{true};
    int questions{0};

    void show_yesno_dialog(const std::string&, const std::string&, const YesNoCallback& callback) override
    {
        ++questions;
        callback(keep_3mf);
    }
    void show_rich_yesno_dialog(
        const std::string&, const std::string&, const std::string&, const YesNoCallback&,
        const CheckBoxCheckedCallback&
    ) override {}
    void show_yesnocancel_dialog(
        const std::string&, const std::string&, const Button&, const Button&, const Button&
    ) override {}
    void show_info_dialog(const std::string&, const std::string&, bool) override {}
    void show_warning_dialog(const std::string&, const std::string&) override {}
    void show_error_dialog(const std::string&, const std::string&) override {}
    std::optional<Slic3r::Biz::StepLoadDialogResult>
    show_load_step_dialog(const std::string&, double, double, bool) override { return std::nullopt; }
};

} // namespace

TEST_CASE_METHOD(
    PhysicalPrinterFromProjectFixture,
    "Opening a 3MF chooses between embedded and saved printer materials",
    "[ProjectInteractor][project][preset]"
)
{
    auto& preset = project_interactor->preset_interactor();
    const auto& materials = preset.material_presets().at(0).items();
    REQUIRE(materials.size() >= 2);
    const std::string embedded_id = materials.at(0).id;
    const std::string saved_id = materials.at(1).id;
    REQUIRE(embedded_id != saved_id);
    preset.select_material_preset(0, embedded_id, true);
    const std::string printer_id = preset.selected_printer_preset().printer.id;
    const fs::path path = store_selected_project();

    bool saved_available = true;
    std::string stored_id = saved_id;
    preset.set_material_selection_persistence(
        [&](const std::string& id) -> std::optional<std::vector<std::string>> {
            if (saved_available && id == printer_id)
                return std::vector<std::string>{stored_id};
            return std::nullopt;
        },
        [](const std::string&, const std::vector<std::string>&) {}
    );
    MaterialChoiceDialog dialog;
    project_interactor->set_dialog_provider(&dialog);

    bool dialog_available = true;
    SECTION("Keep 3MF filaments") { dialog.keep_3mf = true; }
    SECTION("Use saved printer filaments") { dialog.keep_3mf = false; }
    SECTION("No saved printer filaments") { saved_available = false; }
    SECTION("Empty saved printer filaments") { stored_id.clear(); }
    SECTION("Unavailable saved filament") {
        dialog.keep_3mf = false;
        stored_id = "missing-material-preset";
    }
    SECTION("No dialog provider") {
        dialog_available = false;
        project_interactor->set_dialog_provider(nullptr);
    }

    load(path);
    CHECK(dialog.questions == (saved_available && !stored_id.empty() && dialog_available ? 1 : 0));
    const bool restored_saved = saved_available && !dialog.keep_3mf && stored_id == saved_id;
    CHECK(preset.selected_printer_preset().materials.at(0).id
          == (restored_saved ? saved_id : embedded_id));

    const std::string original_hw = current_hw_config().id;
    const std::string changed_id = restored_saved ? embedded_id : saved_id;
    preset.select_material_preset(0, changed_id, true);
    std::string other_hw;
    const auto& configs = preset.printer_configs().items();
    for (size_t i = 0; i < configs.size(); ++i) {
        const auto& hw = workbench.preset_bundle().printer_configs.at(configs.at(i).hw_printer_config_id);
        if (hw.id != original_hw && hw.technology == Slic3r::Domain::PrinterTechnology::FFF
            && !std::ranges::empty(preset.get_printer_presets(hw.id))) {
            other_hw = hw.id;
            break;
        }
    }
    REQUIRE_FALSE(other_hw.empty());
    preset.select_printer_config(other_hw);
    preset.select_printer_config(original_hw);
    CHECK(preset.selected_printer_preset().materials.at(0).id == changed_id);
    project_interactor->set_dialog_provider(nullptr);
}

TEST_CASE_METHOD(
    PhysicalPrinterFromProjectFixture,
    "Opening a multi-slot 3MF applies saved filaments once",
    "[ProjectInteractor][project][preset]"
)
{
    auto& preset = project_interactor->preset_interactor();
    const auto& configs = preset.printer_configs().items();
    std::string multi_slot_hw;
    for (size_t i = 0; i < configs.size(); ++i) {
        const auto& hw = workbench.preset_bundle().printer_configs.at(configs.at(i).hw_printer_config_id);
        if (hw.material_slot_count() > 1 && !std::ranges::empty(preset.get_printer_presets(hw.id))) {
            multi_slot_hw = hw.id;
            break;
        }
    }
    REQUIRE_FALSE(multi_slot_hw.empty());
    preset.select_printer_config(multi_slot_hw);
    REQUIRE(preset.material_presets().size() > 1);
    const std::string embedded_id = preset.selected_printer_preset().materials.at(1).id;
    const auto& choices = preset.material_presets().at(1).items();
    std::string saved_id;
    for (size_t i = 0; i < choices.size(); ++i) {
        if (choices.at(i).id != embedded_id) {
            saved_id = choices.at(i).id;
            break;
        }
    }
    REQUIRE_FALSE(saved_id.empty());
    const std::string printer_id = preset.selected_printer_preset().printer.id;
    std::vector<std::string> saved;
    for (const auto& material : preset.selected_printer_preset().materials)
        saved.push_back(material.id);
    const std::string first_slot = saved.at(0);
    saved.at(1) = saved_id;
    const fs::path path = store_selected_project();
    preset.set_material_selection_persistence(
        [&](const std::string& id) -> std::optional<std::vector<std::string>> {
            return id == printer_id ? std::optional<std::vector<std::string>>(saved) : std::nullopt;
        },
        [](const std::string&, const std::vector<std::string>&) {}
    );
    MaterialChoiceDialog dialog;
    dialog.keep_3mf = false;
    project_interactor->set_dialog_provider(&dialog);
    load(path);
    REQUIRE(dialog.questions == 1);
    CHECK(preset.selected_printer_preset().materials.at(0).id == first_slot);
    CHECK(preset.selected_printer_preset().materials.at(1).id == saved_id);

    const SelectionId original_container = project_interactor->selected_config_container_id();
    preset.select_material_preset(1, embedded_id, true);
    project_interactor->add_config_container();
    project_interactor->select_config_container(original_container);
    CHECK(preset.selected_printer_preset().materials.at(1).id == embedded_id);
    project_interactor->set_dialog_provider(nullptr);
}

TEST_CASE_METHOD(
    PhysicalPrinterFromProjectFixture,
    "The 3MF filament choice applies to every loaded config container",
    "[ProjectInteractor][project][preset]"
)
{
    auto& preset = project_interactor->preset_interactor();
    const auto& choices = preset.material_presets().at(0).items();
    REQUIRE(choices.size() >= 2);
    const std::string embedded_id = choices.at(0).id;
    const std::string saved_id = choices.at(1).id;
    preset.select_material_preset(0, embedded_id, true);
    const std::string printer_id = preset.selected_printer_preset().printer.id;
    project_interactor->add_config_container();
    REQUIRE(preset.selected_printer_preset().printer.id == printer_id);
    preset.select_material_preset(0, embedded_id, true);
    const fs::path path = store_selected_project();
    preset.set_material_selection_persistence(
        [&](const std::string& id) -> std::optional<std::vector<std::string>> {
            return id == printer_id ? std::make_optional(std::vector<std::string>{saved_id})
                                    : std::nullopt;
        },
        [](const std::string&, const std::vector<std::string>&) {}
    );
    MaterialChoiceDialog dialog;
    dialog.keep_3mf = false;
    project_interactor->set_dialog_provider(&dialog);
    load(path);
    REQUIRE(dialog.questions == 1);
    const auto& containers = project_interactor->selected_project().config_containers();
    REQUIRE(containers.size() == 2);
    std::vector<SelectionId> ids;
    for (const auto& container : containers)
        ids.push_back(container->id().id);
    for (SelectionId id : ids) {
        project_interactor->select_config_container(id);
        CHECK(preset.selected_printer_preset().materials.at(0).id == saved_id);
    }
    project_interactor->set_dialog_provider(nullptr);
}

TEST_CASE_METHOD(
    PhysicalPrinterFromProjectFixture,
    "Opening an SLA 3MF does not ask about filament selections",
    "[ProjectInteractor][project][preset]"
)
{
    auto& preset = project_interactor->preset_interactor();
    const auto& configs = preset.printer_configs().items();
    std::string sla_hw;
    for (size_t i = 0; i < configs.size(); ++i) {
        const auto& hw = workbench.preset_bundle().printer_configs.at(configs.at(i).hw_printer_config_id);
        if (hw.technology == Slic3r::Domain::PrinterTechnology::SLA
            && !std::ranges::empty(preset.get_printer_presets(hw.id))) {
            sla_hw = hw.id;
            break;
        }
    }
    REQUIRE_FALSE(sla_hw.empty());
    preset.select_printer_config(sla_hw);
    const std::string embedded_id = preset.selected_printer_preset().materials.at(0).id;
    const fs::path path = store_selected_project();
    preset.set_material_selection_persistence(
        [](const std::string&) -> std::optional<std::vector<std::string>> {
            return std::vector<std::string>{"saved-material"};
        },
        [](const std::string&, const std::vector<std::string>&) {}
    );
    MaterialChoiceDialog dialog;
    dialog.keep_3mf = false;
    project_interactor->set_dialog_provider(&dialog);
    load(path);
    CHECK(dialog.questions == 0);
    CHECK(preset.selected_printer_preset().materials.at(0).id == embedded_id);
    project_interactor->set_dialog_provider(nullptr);
}

TEST_CASE_METHOD(
    PhysicalPrinterFromProjectFixture,
    "3MF without physical printer and no compatible printer gets a runtime printer",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    const std::string hw_config_name = current_hw_config().name;
    const fs::path path              = store_selected_project();

    load(path);

    REQUIRE(physical_printers().selected_physical_printer_data() != nullptr);
    const PhysicalPrinterConfig& printer = *physical_printers().selected_physical_printer_data();
    CHECK(printer.is_runtime);
    CHECK(printer.name == hw_config_name);
    REQUIRE(printer.hw_config.has_value());
    CHECK(printer.hw_config->id == current_hw_config().id);
    CHECK(current_hw_config().name == hw_config_name);
    CHECK(selected_config_container().physical_printer_selection().uuid == printer.uuid);
    CHECK(runtime_printer_count() == 1);
}

TEST_CASE_METHOD(
    PhysicalPrinterFromProjectFixture,
    "3MF with compatible stored physical printer selects it",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    const std::string uuid = create_stored_printer("Stored printer", current_hw_config());
    REQUIRE(selected_config_container().physical_printer_selection().uuid == uuid);
    const fs::path path = store_selected_project();

    load(path);

    CHECK(physical_printers().selected_uuid() == uuid);
    REQUIRE(physical_printers().selected_physical_printer_data() != nullptr);
    CHECK_FALSE(physical_printers().selected_physical_printer_data()->is_runtime);
    CHECK(selected_config_container().physical_printer_selection().uuid == uuid);
    CHECK(selected_config_container().physical_printer_selection().name == "Stored printer");
    CHECK(runtime_printer_count() == 0);
}

TEST_CASE_METHOD(
    PhysicalPrinterFromProjectFixture,
    "3MF with incompatible stored physical printer keeps its preset",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    Slic3r::Domain::Preset::HwPrinterConfig incompatible_hw_config = current_hw_config();
    incompatible_hw_config.model.model += "_incompatible";
    const std::string uuid = create_stored_printer("Office printer", incompatible_hw_config);
    selected_config_container().physical_printer_selection() = {uuid, "Office printer"};

    const std::string hw_config_name = current_hw_config().name;
    const fs::path path              = store_selected_project();

    load(path);

    REQUIRE(physical_printers().selected_physical_printer_data() != nullptr);
    const PhysicalPrinterConfig& printer = *physical_printers().selected_physical_printer_data();
    CHECK(printer.is_runtime);
    CHECK(printer.uuid != uuid);
    CHECK(printer.name == "Office printer");
    CHECK(current_hw_config().name == hw_config_name);
    CHECK(runtime_printer_count() == 1);
}

TEST_CASE_METHOD(
    PhysicalPrinterFromProjectFixture,
    "Runtime physical printers do not leak to other projects",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    const SelectionId initial_project_id = project_interactor->selected_project_id();
    const fs::path path          = store_selected_project();
    const SelectionId project_id = load(path);
    const std::string uuid       = physical_printers().selected_uuid();
    REQUIRE(runtime_printer_count() == 1);

    const SelectionId other_project_id = project_interactor->new_project();
    CHECK(runtime_printer_count() == 0);
    CHECK(physical_printers().selected_physical_printer_data() == nullptr);
    CHECK(physical_printers().selected_uuid().empty());

    project_interactor->select_project(project_id);
    CHECK(runtime_printer_count() == 1);
    CHECK(physical_printers().selected_uuid() == uuid);

    project_interactor->select_project(other_project_id);
    CHECK(runtime_printer_count() == 0);
    CHECK(physical_printers().selected_uuid().empty());

    project_interactor->select_project(project_id);
    project_interactor->select_project(initial_project_id);
    CHECK(runtime_printer_count() == 0);
    CHECK(physical_printers().selected_uuid().empty());
}

TEST_CASE_METHOD(
    PhysicalPrinterFromProjectFixture,
    "New config container selects compatible local printer",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    Slic3r::Domain::Preset::HwPrinterConfig incompatible_hw_config = current_hw_config();
    incompatible_hw_config.model.model += "_incompatible";
    const std::string incompatible_uuid =
        create_stored_printer("Office printer", incompatible_hw_config);
    const std::string compatible_uuid = create_stored_printer("Local printer", current_hw_config());
    physical_printers().select_uuid(incompatible_uuid);

    const std::string hw_config_name = current_hw_config().name;
    project_interactor->add_config_container();

    CHECK(physical_printers().selected_uuid() == compatible_uuid);
    CHECK(selected_config_container().physical_printer_selection().uuid == compatible_uuid);
    CHECK(current_hw_config().name == hw_config_name);
}

TEST_CASE_METHOD(
    PhysicalPrinterFromProjectFixture,
    "No physical printer is a valid selection",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    CHECK(physical_printers().selected_physical_printer_data() == nullptr);
    CHECK_FALSE(physical_printers().is_printer_upload_selected());
    CHECK_FALSE(physical_printers().is_connect_printer_selected());

    const std::string uuid = create_stored_printer("Local printer", current_hw_config());
    REQUIRE(physical_printers().selected_uuid() == uuid);

    physical_printers().remove_uuid(uuid);
    stored_uuids.clear();
    CHECK(physical_printers().selected_physical_printer_data() == nullptr);

    project_interactor->add_config_container();
    CHECK(physical_printers().selected_physical_printer_data() == nullptr);
}

TEST_CASE_METHOD(
    PhysicalPrinterFromProjectFixture,
    "Saved physical printer is selected only when compatible",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    Slic3r::Domain::Preset::HwPrinterConfig incompatible_hw_config = current_hw_config();
    incompatible_hw_config.model.model += "_incompatible";

    PhysicalPrinterConfig incompatible;
    incompatible.payload   = FileSystemExport{false};
    incompatible.name      = "Office printer";
    incompatible.hw_config = incompatible_hw_config;
    stored_uuids.push_back(physical_printers().save_physical_printer(incompatible));
    CHECK(physical_printers().selected_physical_printer_data() == nullptr);

    physical_printers().select_default();
    CHECK(physical_printers().selected_physical_printer_data() == nullptr);

    PhysicalPrinterConfig compatible = incompatible;
    compatible.name      = "Local printer";
    compatible.hw_config = current_hw_config();
    stored_uuids.push_back(physical_printers().save_physical_printer(compatible));

    const std::string hw_config_name = current_hw_config().name;
    physical_printers().select_default();
    CHECK(physical_printers().selected_uuid() == stored_uuids.back());
    CHECK(current_hw_config().name == hw_config_name);
}

TEST_CASE_METHOD(
    PhysicalPrinterFromProjectFixture,
    "Picked physical printer gives its sheet to the config container",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    const Slic3r::Domain::Preset::HwSheetConfig sheet = other_sheet();
    Slic3r::Domain::Preset::HwPrinterConfig hw_config = current_hw_config();
    hw_config.sheet                                   = sheet;

    create_stored_printer("Local printer", hw_config);

    CHECK(selected_config_container().selected_preset().hw_config.sheet.id == sheet.id);
    CHECK(current_hw_config().sheet.id == sheet.id);
}

namespace {

struct ConnectSelectPrinterFixture : public PhysicalPrinterFromProjectFixture,
                                     public Slic3r::Biz::Connect::IConnectHandlerListener,
                                     public Slic3r::Biz::Preset::IPrinterPresetSelectorListener
{
    ConnectSelectPrinterFixture()
    {
        using namespace Slic3r::Biz::Network;
        configure_http_factory_with_mock();
        MockHttpProvider::get().set_create_fn(
            [this](IHttp::RequestMethod, const std::string& url, IHttp::RetryFn retry_fn)
            {
                auto http = std::make_unique<MockHttp>(url, std::move(retry_fn));
                http->set_perform_override_fn(
                    [body = printer_list.dump()](MockHttp* performed, const HttpRetryOpt&)
                    { performed->invoke_complete(body, 200); }
                );
                return http;
            }
        );
        connect_message_handler().add_listener<IConnectHandlerListener>(this);
        physical_printers()
            .printer_preset_selector()
            .add_listener<Slic3r::Biz::Preset::IPrinterPresetSelectorListener>(this);
    }

    ~ConnectSelectPrinterFixture()
    {
        Slic3r::Biz::PhysicalPrinter::PhysicalPrinterStorage storage;
        for (const nlohmann::json& printer : printer_list["printers"]) {
            const std::string uuid = printer["uuid"].get<std::string>();
            if (storage.all_printers().contains(uuid)) {
                storage.remove_one(uuid);
            }
        }
        physical_printers()
            .printer_preset_selector()
            .remove_listener<Slic3r::Biz::Preset::IPrinterPresetSelectorListener>(this);
        connect_message_handler().remove_listener<IConnectHandlerListener>(this);
    }

    void on_connect_handler_error(const std::string& msg) override
    {
        errors.push_back(msg);
    }

    void on_printer_preset_selection_warning(const std::string& msg) override
    {
        warnings.push_back(msg);
    }

    Slic3r::Biz::Connect::ConnectMessageHandler& connect_message_handler()
    {
        return project_interactor->connect_message_handler();
    }

    void add_connect_printer(
        const std::string& uuid,
        const Slic3r::Domain::Preset::HwPrinterConfig& hw_config,
        const std::vector<std::string>& material_types = {}
    )
    {
        nlohmann::json tools = nlohmann::json::object();
        for (size_t i = 0; i < hw_config.tool_count; ++i) {
            tools[std::to_string(i)] = {{"class", "FFF"}, {"features", hw_config.tools.at(i).features}};
            if (i < material_types.size()) {
                tools[std::to_string(i)]["material_package_instance"] = {
                    {"package", {{"material", {{"type", material_types[i]}}}}}
                };
            }
        }
        printer_list["printers"].push_back({
            {"uuid", uuid},
            {"name", "Connect printer"},
            {"model", hw_config.model.model},
            {"base_model", hw_config.model.base_model},
            {"tool_count", hw_config.tool_count},
            {"tools", tools},
        });
    }

    template <typename Predicate>
    void select_from_connect(const std::string& uuid, Predicate&& finished)
    {
        connect_message_handler().handle_select_printer_message(
            nlohmann::json{{"uuid", uuid}}.dump()
        );
        dispatch_until(finished);
    }

    template <typename Predicate>
    void refetch_connect_printers(Predicate&& finished)
    {
        physical_printers().connect_printer_service().fetch_printer_list(
            [](const std::string&) {},
            [](const std::string&) {}
        );
        dispatch_until(finished);
    }

    template <typename Predicate>
    void dispatch_until(Predicate&& finished)
    {
        const std::chrono::steady_clock::time_point deadline =
            std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!finished() && std::chrono::steady_clock::now() < deadline) {
            dispatcher.dispatch_enqueued();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    const Slic3r::Domain::Preset::HwPrinterConfig* find_other_tool_config()
    {
        const auto& items = project_interactor->preset_interactor().printer_configs().items();
        for (size_t i = 0, n = items.size(); i < n; ++i) {
            const auto& hw_config =
                workbench.preset_bundle().printer_configs.at(items.at(i).hw_printer_config_id);
            if (hw_config.model == current_hw_config().model
                && hw_config.tool_count == 1
                && hw_config.feeders.empty()
                && hw_config.tools.at(0).id != current_hw_config().tools.at(0).id)
            {
                return &hw_config;
            }
        }
        return nullptr;
    }

    const Slic3r::Domain::Preset::HwPrinterConfig* find_other_model_config()
    {
        const auto& items = project_interactor->preset_interactor().printer_configs().items();
        for (size_t i = 0, n = items.size(); i < n; ++i) {
            const auto& hw_config =
                workbench.preset_bundle().printer_configs.at(items.at(i).hw_printer_config_id);
            if (hw_config.technology == current_hw_config().technology
                && !(hw_config.model == current_hw_config().model)
                && hw_config.feeders.empty())
            {
                return &hw_config;
            }
        }
        return nullptr;
    }

    const Slic3r::Domain::Preset::HwPrinterConfig* find_config_without_printer_presets()
    {
        auto& preset_interactor = project_interactor->preset_interactor();
        const auto& items       = preset_interactor.printer_configs().items();
        for (size_t i = 0, n = items.size(); i < n; ++i) {
            const auto& hw_config =
                workbench.preset_bundle().printer_configs.at(items.at(i).hw_printer_config_id);
            if (hw_config.feeders.empty()
                && std::ranges::empty(preset_interactor.get_printer_presets(hw_config.id)))
            {
                return &hw_config;
            }
        }
        return nullptr;
    }

    std::string selected_filament_type(size_t slot)
    {
        const Slic3r::Domain::ConfigValue* value =
            project_interactor->preset_interactor().material_cbi_list().at(slot).find("filament_type");
        if (value == nullptr) {
            return {};
        }
        if (value->holds_alternative<std::vector<std::string>>()) {
            const auto values = value->get<std::vector<std::string>>();
            return values.empty() ? std::string{} : values.front();
        }
        return value->holds_alternative<std::string>() ? value->get<std::string>() : std::string{};
    }

    PhysicalPrinterConfig selected_printer()
    {
        return *physical_printers().selected_physical_printer_data();
    }

    nlohmann::json& connect_tool(size_t tool_index)
    {
        return printer_list["printers"][0]["tools"][std::to_string(tool_index)];
    }

    Slic3r::Biz::PhysicalPrinter::LoadedMaterial loaded_material(size_t slot)
    {
        return Slic3r::Biz::PhysicalPrinter::
            loaded_material(physical_printers().selected_physical_printer_data(), slot);
    }

    Slic3r::Biz::PhysicalPrinter::ConnectMatch material_match(size_t slot)
    {
        return Slic3r::Biz::PhysicalPrinter::material_match(
            physical_printers().selected_physical_printer_data(),
            project_interactor->preset_interactor().selected_printer_preset(),
            slot
        );
    }

    Slic3r::Biz::PhysicalPrinter::ConnectMatch nozzle_match(size_t tool)
    {
        return Slic3r::Biz::PhysicalPrinter::nozzle_match(
            physical_printers().selected_physical_printer_data(),
            project_interactor->preset_interactor().selected_printer_preset(),
            tool
        );
    }

    nlohmann::json printer_list{{"printers", nlohmann::json::array()}};
    std::vector<std::string> errors;
    std::vector<std::string> warnings;
};

struct PrinterUpdateCounter : public Slic3r::Biz::PhysicalPrinter::IPhysicalPrinterChangedListener
{
    void on_selected_physical_printer_changed() override {}

    void on_selected_physical_printer_updated() override
    {
        ++count;
    }

    int count{0};
};

} // namespace

TEST_CASE_METHOD(
    ConnectSelectPrinterFixture,
    "Set as current in Connect selects the Connect physical printer",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    const Slic3r::Domain::Preset::HwPrinterConfig* target = find_other_tool_config();
    REQUIRE(target != nullptr);
    const std::string target_tool_id = target->tools.at(0).id;

    const std::string uuid = "c0ffee00-0000-0000-0000-000000000001";
    add_connect_printer(uuid, *target);

    select_from_connect(uuid, [&] { return physical_printers().selected_uuid() == uuid; });

    CHECK(errors.empty());
    CHECK(physical_printers().selected_uuid() == uuid);
    CHECK(physical_printers().is_connect_printer_selected());
    CHECK(selected_config_container().physical_printer_selection().uuid == uuid);
    REQUIRE(current_hw_config().tools.size() == 1);
    CHECK(current_hw_config().tools.at(0).id == target_tool_id);
}

TEST_CASE_METHOD(
    ConnectSelectPrinterFixture,
    "Set as current in Connect with unknown printer keeps the selection",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    add_connect_printer("c0ffee00-0000-0000-0000-000000000001", current_hw_config());
    const std::string uuid           = create_stored_printer("Local printer", current_hw_config());
    const std::string hw_config_name = current_hw_config().name;

    select_from_connect("c0ffee00-0000-0000-0000-00000000dead", [&] { return !errors.empty(); });

    CHECK(errors.size() == 1);
    CHECK(physical_printers().selected_uuid() == uuid);
    CHECK(current_hw_config().name == hw_config_name);
}

TEST_CASE_METHOD(
    ConnectSelectPrinterFixture,
    "A Connect file download request for another server is reported and not started",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    const std::shared_ptr<size_t> request_count = std::make_shared<size_t>(0);
    Slic3r::Biz::Network::MockHttpProvider::get().set_create_fn(
        [request_count](
            Slic3r::Biz::Network::IHttp::RequestMethod,
            const std::string& url,
            Slic3r::Biz::Network::IHttp::RetryFn retry_fn
        )
        {
            ++*request_count;
            return std::make_unique<Slic3r::Biz::Network::MockHttp>(url, std::move(retry_fn));
        }
    );

    const std::optional<Slic3r::Biz::Connect::ConnectFileDownload> started =
        connect_message_handler().handle_file_download_message(
            R"({"action":"REQUEST_FILE_DOWNLOAD","name":"part.bgcode","url":"https://evil.example/part.bgcode"})",
            "https://connect.prusa3d.com"
        );
    dispatcher.dispatch_enqueued();

    CHECK_FALSE(started.has_value());
    CHECK(errors.size() == 1);
    CHECK(*request_count == 0);
}

TEST_CASE_METHOD(
    ConnectSelectPrinterFixture,
    "Connect physical printer is compatible with the printer config it selected",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    const Slic3r::Domain::Preset::HwPrinterConfig* target = find_other_tool_config();
    REQUIRE(target != nullptr);

    const std::string uuid = "c0ffee00-0000-0000-0000-000000000001";
    add_connect_printer(uuid, *target);
    select_from_connect(uuid, [&] { return physical_printers().selected_uuid() == uuid; });

    REQUIRE(physical_printers().selected_physical_printer_data() != nullptr);
    CHECK(Slic3r::Biz::PhysicalPrinter::is_physical_printer_compatible(
        *physical_printers().selected_physical_printer_data(),
        current_hw_config()
    ));
}

TEST_CASE_METHOD(
    ConnectSelectPrinterFixture,
    "Set as current in Connect without matching printer profile keeps the selection",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    const Slic3r::Domain::Preset::HwPrinterConfig* target = find_config_without_printer_presets();
    REQUIRE(target != nullptr);

    const std::string stored_uuid    = create_stored_printer("Local printer", current_hw_config());
    const std::string hw_config_name = current_hw_config().name;

    const std::string uuid = "c0ffee00-0000-0000-0000-000000000001";
    add_connect_printer(uuid, *target);
    select_from_connect(uuid, [&] { return !warnings.empty(); });

    CHECK(warnings.size() == 1);
    CHECK(physical_printers().selected_uuid() == stored_uuid);
    CHECK(selected_config_container().physical_printer_selection().uuid == stored_uuid);
    CHECK(current_hw_config().name == hw_config_name);
}

TEST_CASE_METHOD(
    ConnectSelectPrinterFixture,
    "Set as current in Connect selects the loaded filament",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    const std::string filament_type = selected_filament_type(0);
    REQUIRE(!filament_type.empty());

    const std::string uuid = "c0ffee00-0000-0000-0000-000000000001";
    add_connect_printer(uuid, current_hw_config(), {filament_type});
    select_from_connect(uuid, [&] { return physical_printers().selected_uuid() == uuid; });

    CHECK(errors.empty());
    CHECK(warnings.empty());
    CHECK(physical_printers().selected_uuid() == uuid);
    CHECK(selected_filament_type(0) == filament_type);
}

TEST_CASE_METHOD(
    ConnectSelectPrinterFixture,
    "Set as current in Connect warns about loaded filament without profile",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    const std::string filament_type = selected_filament_type(0);

    const std::string uuid = "c0ffee00-0000-0000-0000-000000000001";
    add_connect_printer(uuid, current_hw_config(), {"UNKNOWN_FILAMENT"});
    select_from_connect(uuid, [&] { return physical_printers().selected_uuid() == uuid; });

    CHECK(errors.empty());
    CHECK(warnings.size() == 1);
    CHECK(physical_printers().selected_uuid() == uuid);
    CHECK(selected_filament_type(0) == filament_type);
}

TEST_CASE_METHOD(
    ConnectSelectPrinterFixture,
    "Connect match follows the material type loaded in the printer",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    using Slic3r::Biz::PhysicalPrinter::ConnectMatch;
    using Slic3r::Biz::PhysicalPrinter::IPhysicalPrinterChangedListener;

    const std::string filament_type = selected_filament_type(0);
    REQUIRE(!filament_type.empty());

    CHECK(material_match(0) == ConnectMatch::None);
    CHECK(nozzle_match(0) == ConnectMatch::None);

    const std::string uuid = "c0ffee00-0000-0000-0000-000000000001";
    add_connect_printer(uuid, current_hw_config(), {filament_type});
    select_from_connect(uuid, [&] { return physical_printers().selected_uuid() == uuid; });
    REQUIRE(physical_printers().selected_uuid() == uuid);

    CHECK(loaded_material(0).type == filament_type);
    CHECK(loaded_material(0).matdb_uuid.empty());
    CHECK(loaded_material(1).type.empty());
    CHECK(material_match(0) == ConnectMatch::Match);
    CHECK(nozzle_match(0) == ConnectMatch::Match);
    CHECK(material_match(1) == ConnectMatch::None);

    PrinterUpdateCounter counter;
    physical_printers().add_listener<IPhysicalPrinterChangedListener>(&counter);

    connect_tool(0)["material_package_instance"]["package"]["material"]["type"] =
        "UNKNOWN_FILAMENT";
    refetch_connect_printers([&] { return counter.count > 0; });

    CHECK(counter.count == 1);
    CHECK(material_match(0) == ConnectMatch::Mismatch);

    connect_tool(0)["material_package_instance"] = nullptr;
    refetch_connect_printers([&] { return counter.count > 1; });

    CHECK(material_match(0) == ConnectMatch::None);
    CHECK(nozzle_match(0) == ConnectMatch::Match);

    physical_printers().remove_listener<IPhysicalPrinterChangedListener>(&counter);
}

TEST_CASE_METHOD(
    ConnectSelectPrinterFixture,
    "Connect match compares the material when the printer reports its uuid",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    using Slic3r::Biz::PhysicalPrinter::ConnectMatch;

    const std::string filament_type = selected_filament_type(0);
    REQUIRE(!filament_type.empty());

    const std::string uuid       = "c0ffee00-0000-0000-0000-000000000001";
    const std::string spool_uuid = "f7bf0baf-0419-51ee-89ec-f6fc6020f7b6";
    add_connect_printer(uuid, current_hw_config(), {filament_type});
    connect_tool(0)["material_package_instance"]["package"]["material"]["uuid"] = spool_uuid;
    select_from_connect(uuid, [&] { return physical_printers().selected_uuid() == uuid; });
    REQUIRE(physical_printers().selected_uuid() == uuid);

    CHECK(loaded_material(0).matdb_uuid == spool_uuid);
    CHECK(material_match(0) == ConnectMatch::Mismatch);

    project_interactor->preset_interactor().set_material_matdb_uuid(0, spool_uuid);

    CHECK(material_match(0) == ConnectMatch::Match);
}

TEST_CASE_METHOD(
    ConnectSelectPrinterFixture,
    "Connect match follows the nozzle of the printer",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    using Slic3r::Biz::PhysicalPrinter::ConnectMatch;

    const Slic3r::Domain::Preset::HwPrinterConfig* other = find_other_tool_config();
    REQUIRE(other != nullptr);

    const std::string uuid = "c0ffee00-0000-0000-0000-000000000001";
    add_connect_printer(uuid, current_hw_config());
    select_from_connect(uuid, [&] { return physical_printers().selected_uuid() == uuid; });
    REQUIRE(physical_printers().selected_uuid() == uuid);
    CHECK(nozzle_match(0) == ConnectMatch::Match);

    connect_tool(0)["features"] = other->tools.at(0).features;
    refetch_connect_printers([&] { return nozzle_match(0) == ConnectMatch::Mismatch; });

    CHECK(nozzle_match(0) == ConnectMatch::Mismatch);
}

TEST_CASE_METHOD(
    ConnectSelectPrinterFixture,
    "Saved Connect printer changes the nozzle of the current config container only",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    using namespace Slic3r::Biz::PhysicalPrinter;

    const Slic3r::Domain::Preset::HwPrinterConfig* other = find_other_tool_config();
    REQUIRE(other != nullptr);
    const std::string other_tool_id    = other->tools.at(0).id;
    const std::string reported_tool_id = current_hw_config().tools.at(0).id;

    const std::string uuid = "c0ffee00-0000-0000-0000-000000000001";
    add_connect_printer(uuid, current_hw_config(), {"UNKNOWN_FILAMENT"});
    select_from_connect(uuid, [&] { return physical_printers().selected_uuid() == uuid; });
    REQUIRE(physical_printers().selected_uuid() == uuid);
    const SelectionId first_container = project_interactor->selected_config_container_id();

    project_interactor->add_config_container();
    REQUIRE(physical_printers().select_uuid(uuid));
    REQUIRE(current_hw_config().tools.at(0).id == reported_tool_id);
    auto& preset_interactor = project_interactor->preset_interactor();
    CHECK(preset_interactor.get_tool_items(*selected_printer().hw_config).tool_defs.size() > 1);
    CHECK(preset_interactor.get_sheet_items(*selected_printer().hw_config).sheet_defs.size() > 1);
    const size_t warning_count = warnings.size();

    PhysicalPrinterConfig edited  = selected_printer();
    edited.hw_config->tools.at(0) = other->tools.at(0);
    REQUIRE(physical_printers().create_or_save_physical_printer(edited));

    CHECK(physical_printers().selected_uuid() == uuid);
    CHECK(selected_config_container().physical_printer_selection().uuid == uuid);
    CHECK(current_hw_config().tools.at(0).id == other_tool_id);
    CHECK(selected_printer().hw_config->tools.at(0).id == reported_tool_id);
    CHECK(nozzle_match(0) == ConnectMatch::Mismatch);
    CHECK(
        physical_printers().with_selected_nozzles(selected_printer()).hw_config->tools.at(0).id
        == other_tool_id
    );
    CHECK_FALSE(is_physical_printer_compatible(selected_printer(), current_hw_config()));
    CHECK(is_physical_printer_compatible(selected_printer(), current_hw_config(), false));
    CHECK(warnings.size() == warning_count);

    project_interactor->select_config_container(first_container);
    CHECK(current_hw_config().tools.at(0).id == reported_tool_id);
}

TEST_CASE_METHOD(
    ConnectSelectPrinterFixture,
    "Sheet saved for a Connect printer is kept and reaches the config container",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    using namespace Slic3r::Biz::PhysicalPrinter;

    const Slic3r::Domain::Preset::HwSheetConfig sheet = other_sheet();

    const std::string uuid = "c0ffee00-0000-0000-0000-000000000001";
    add_connect_printer(uuid, current_hw_config());
    select_from_connect(uuid, [&] { return physical_printers().selected_uuid() == uuid; });
    REQUIRE(physical_printers().selected_uuid() == uuid);

    PhysicalPrinterConfig edited = selected_printer();
    REQUIRE(edited.hw_config->sheet.id != sheet.id);
    edited.hw_config->sheet = sheet;
    REQUIRE(physical_printers().create_or_save_physical_printer(edited));

    CHECK(current_hw_config().sheet.id == sheet.id);
    CHECK(selected_printer().hw_config->sheet.id == sheet.id);

    connect_tool(0)["material_package_instance"]["package"]["material"]["type"] = "PLA";
    refetch_connect_printers([&] { return loaded_material(0).type == "PLA"; });

    CHECK(selected_printer().hw_config->sheet.id == sheet.id);
    CHECK(physical_printers().observable_list().size() == 1);

    const PhysicalPrinterStorage storage;
    REQUIRE(storage.all_printers().contains(uuid));
    const PhysicalPrinterConfig& stored = storage.all_printers().at(uuid);
    CHECK(is_connect_printer(stored));
    CHECK(stored.hw_config->sheet.id == sheet.id);
}

TEST_CASE_METHOD(
    ConnectSelectPrinterFixture,
    "Sheet saved for a Connect printer is dropped when it reports another model",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    const Slic3r::Domain::Preset::HwSheetConfig sheet          = other_sheet();
    const Slic3r::Domain::Preset::HwPrinterConfig* other_model = find_other_model_config();
    REQUIRE(other_model != nullptr);
    REQUIRE(other_model->sheet.id != sheet.id);

    const std::string uuid = "c0ffee00-0000-0000-0000-000000000001";
    add_connect_printer(uuid, current_hw_config());
    select_from_connect(uuid, [&] { return physical_printers().selected_uuid() == uuid; });
    REQUIRE(physical_printers().selected_uuid() == uuid);

    PhysicalPrinterConfig edited = selected_printer();
    edited.hw_config->sheet      = sheet;
    REQUIRE(physical_printers().create_or_save_physical_printer(edited));
    REQUIRE(selected_printer().hw_config->sheet.id == sheet.id);

    printer_list["printers"].clear();
    add_connect_printer(uuid, *other_model);
    const auto& printers = physical_printers().observable_list();
    refetch_connect_printers([&] { return printers.at(0).hw_config->model == other_model->model; });

    REQUIRE(printers.at(0).hw_config->model == other_model->model);
    CHECK(printers.at(0).hw_config->sheet.id != sheet.id);
}

TEST_CASE_METHOD(
    ConnectSelectPrinterFixture,
    "Connect printer with a feeder gets loaded materials per slot",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    using namespace Slic3r::Biz::PhysicalPrinter;

    const Slic3r::Domain::Preset::HwPrinterConfig* with_feeder = nullptr;
    const auto& items = project_interactor->preset_interactor().printer_configs().items();
    for (size_t i = 0, n = items.size(); i < n && with_feeder == nullptr; ++i) {
        const auto& hw_config =
            workbench.preset_bundle().printer_configs.at(items.at(i).hw_printer_config_id);
        if (!hw_config.feeders.empty()) {
            with_feeder = &hw_config;
        }
    }
    REQUIRE(with_feeder != nullptr);

    const std::string uuid = "c0ffee00-0000-0000-0000-000000000001";
    add_connect_printer(uuid, *with_feeder);
    for (const auto& [address, feeder] : with_feeder->feeders) {
        connect_tool(address.at(0))["feeder"] = {
            {"type", "MMU"},
            {"model", feeder.model.model},
            {"base_model", feeder.model.base_model},
            {"num_slots", feeder.slot_count},
        };
    }

    const auto& printers = physical_printers().observable_list();
    refetch_connect_printers([&] { return printers.size() > 0 && printers.at(0).uuid == uuid; });

    REQUIRE(printers.size() > 0);
    const PhysicalPrinterConfig& printer = printers.at(0);
    REQUIRE(printer.uuid == uuid);
    REQUIRE_FALSE(has_unresolved_model(printer));
    const size_t slot_count = with_feeder->material_slot_count();
    CHECK(slot_count > with_feeder->tool_count);
    CHECK(std::get<ConnectUpload>(printer.payload).loaded_materials.size() == slot_count);
}

TEST_CASE_METHOD(
    ConnectSelectPrinterFixture,
    "Material loaded in the Connect printer is listed after the selected material",
    "[ProjectInteractor][PhysicalPrinter]"
)
{
    auto& matdb = project_interactor->matdb_interactor();
    REQUIRE(matdb.init_client((Tests::get_datadir() / "matdb" / "matdb-mini.zip").string()));

    const auto uuid_at = [&](size_t index) { return matdb.result().at(index).material.uuid; };
    const auto query   = [&]
    {
        const std::string loaded_uuid = loaded_material(0).matdb_uuid;
        matdb.query(
            0,
            {},
            std::nullopt,
            false,
            loaded_uuid.empty() ? std::nullopt : std::optional{loaded_uuid}
        );
    };

    query();
    REQUIRE(matdb.result().size() >= 4);
    const std::string loaded = uuid_at(2);
    const std::string other  = uuid_at(3);

    const std::string uuid = "c0ffee00-0000-0000-0000-000000000001";
    add_connect_printer(uuid, current_hw_config(), {selected_filament_type(0)});
    connect_tool(0)["material_package_instance"]["package"]["material"]["uuid"] = loaded;
    select_from_connect(uuid, [&] { return physical_printers().selected_uuid() == uuid; });
    REQUIRE(loaded_material(0).matdb_uuid == loaded);

    query();
    CHECK(uuid_at(0) == loaded);
    CHECK(matdb.result().at(0).is_loaded);
    CHECK_FALSE(matdb.result().at(0).is_selected);
    CHECK_FALSE(matdb.result().at(1).is_loaded);

    project_interactor->preset_interactor().set_material_matdb_uuid(0, other);
    query();
    CHECK(uuid_at(0) == other);
    CHECK(matdb.result().at(0).is_selected);
    CHECK_FALSE(matdb.result().at(0).is_loaded);
    CHECK(uuid_at(1) == loaded);
    CHECK(matdb.result().at(1).is_loaded);

    project_interactor->preset_interactor().set_material_matdb_uuid(0, loaded);
    query();
    CHECK(uuid_at(0) == loaded);
    CHECK(matdb.result().at(0).is_selected);
    CHECK(matdb.result().at(0).is_loaded);
    CHECK(uuid_at(1) != loaded);
}

namespace {

struct EnabledExtrudersFixture :
    public PhysicalPrinterFromProjectFixture,
    public Slic3r::Biz::Preset::IPresetChangedListener
{
    EnabledExtrudersFixture()
    {
        REQUIRE(current_hw_config().material_slot_count() == 1);
        single_slot_id = current_hw_config().id;

        const auto& items = presets().printer_configs().items();
        for (size_t i = 0, n = items.size(); i < n && multi_slot_id.empty(); ++i) {
            const auto& hw_config =
                workbench.preset_bundle().printer_configs.at(items.at(i).hw_printer_config_id);
            if (hw_config.material_slot_count() > 1
                && !std::ranges::empty(presets().get_printer_presets(hw_config.id)))
            {
                multi_slot_id = hw_config.id;
            }
        }
        REQUIRE_FALSE(multi_slot_id.empty());
        presets().select_printer_config(multi_slot_id);
        presets().add_listener<Slic3r::Biz::Preset::IPresetChangedListener>(this);
    }

    ~EnabledExtrudersFixture()
    {
        presets().remove_listener<Slic3r::Biz::Preset::IPresetChangedListener>(this);
    }

    void on_enabled_extruders_changed(SelectionId, SelectionId) override
    {
        ++change_count;
    }

    void on_extruders_disabled(SelectionId, SelectionId, const std::vector<size_t>& slots) override
    {
        disabled_slots = slots;
    }

    Slic3r::Biz::Preset::PresetInteractor& presets()
    {
        return project_interactor->preset_interactor();
    }

    const Slic3r::Domain::Preset::SelectedPreset& selected_preset()
    {
        return selected_config_container().selected_preset();
    }

    /// Only the second extruder enabled.
    std::vector<bool> second_only()
    {
        std::vector<bool> enabled(selected_preset().materials.size());
        enabled.at(1) = true;
        return enabled;
    }

    /// Selects a two-tool printer with a 0.4 HF nozzle and one of @p other_diameter: 0.6 shares
    /// some print presets with it, 0.8 none. Every print preset is printable by the 0.4 HF one.
    void select_two_nozzle_printer(double other_diameter = 0.6, bool other_first = false)
    {
        const auto single_tool = [this](const std::string& tool_id)
        {
            const auto configs = workbench.preset_bundle().printer_configs | std::views::values;
            const auto it      = std::ranges::find_if(
                configs,
                [&tool_id](const Slic3r::Domain::Preset::HwPrinterConfig& config)
                { return config.material_slot_count() == 1 && config.tools.front().id == tool_id; }
            );
            REQUIRE(it != std::ranges::end(configs));
            return *it;
        };
        Slic3r::Domain::Preset::HwToolConfig other = single_tool("0.6HF").tools.front();
        other.id                                   = fmt::format("{}HF", other_diameter);
        other.name                                 = fmt::format("{} HF", other_diameter);
        other.features["nozzle_diameter"] = Slic3r::Domain::Preset::FeatureValue{other_diameter};

        Slic3r::Domain::Preset::HwPrinterConfig hw_config = single_tool("0.4HF");
        hw_config.id         = fmt::format("two-nozzles-{}-{}", other.id, other_first);
        hw_config.name       = "Two nozzles " + other.name;
        hw_config.tool_count = 2;
        hw_config.tools
            .insert(other_first ? hw_config.tools.begin() : hw_config.tools.end(), other);
        REQUIRE(presets().update_changed_printer_configs({hw_config}, false));
        presets().select_printer_config(hw_config.id);
    }

    size_t print_count()
    {
        return presets().print_presets().items().size();
    }

    /// Selects a print preset which the extruder of @p slot cannot print and returns its id.
    std::string select_print_without(size_t slot)
    {
        for (size_t index = 0; index < print_count(); ++index) {
            const std::string id = presets().print_presets().items().at(index).id;
            presets().select_print_preset(id);
            if (!selected_preset().has_tool_print_preset(slot)) {
                return id;
            }
        }
        return {};
    }

    std::string single_slot_id;
    std::string multi_slot_id;
    size_t change_count{0};
    std::vector<size_t> disabled_slots;
};

} // namespace

TEST_CASE_METHOD(
    EnabledExtrudersFixture,
    "Only the first extruder is enabled by default",
    "[ProjectInteractor][EnabledExtruders]"
)
{
    CHECK(selected_preset().is_extruder_enabled(0));
    for (size_t slot = 1; slot < selected_preset().materials.size(); ++slot) {
        CHECK_FALSE(selected_preset().is_extruder_enabled(slot));
    }
}

TEST_CASE_METHOD(
    EnabledExtrudersFixture,
    "Setting enabled extruders notifies the listeners",
    "[ProjectInteractor][EnabledExtruders]"
)
{
    presets().set_enabled_extruders(second_only());

    CHECK(change_count == 1);
    CHECK_FALSE(selected_preset().is_extruder_enabled(0));
    CHECK(selected_preset().is_extruder_enabled(1));
}

TEST_CASE_METHOD(
    EnabledExtrudersFixture,
    "Enabled extruders survive a 3MF round trip",
    "[ProjectInteractor][EnabledExtruders]"
)
{
    const std::vector<bool> second = second_only();
    Slic3r::Domain::ModelObject* object =
        project_interactor->selected_project().model().add_object();
    object->add_instance();
    Slic3r::Biz::Algorithms::ModelObject::
        add_volume(object, Slic3r::Biz::Algorithms::TriangleMesh::make_cube(10., 10., 10.));

    SECTION("set by the user")
    {
        presets().set_enabled_extruders(second);

        load(store_selected_project());

        CHECK(selected_preset().enabled_extruders == second);
    }

    SECTION("project without them gets the default")
    {
        load(store_selected_project());

        CHECK(selected_preset().enabled_extruders.empty());
        CHECK(selected_preset().is_extruder_enabled(0));
    }

    SECTION("project without them enables the extruders it uses")
    {
        object->object_settings.items.opt("extruder").set(3);

        load(store_selected_project());

        CHECK(selected_preset().enabled_extruders == std::vector<bool>{true, false, true, false});
    }

    SECTION("stored flags are kept when another extruder is used")
    {
        presets().set_enabled_extruders(second);
        object->object_settings.items.opt("extruder").set(3);

        load(store_selected_project());

        CHECK(selected_preset().enabled_extruders == second);
    }
}

TEST_CASE_METHOD(
    EnabledExtrudersFixture,
    "Printer with fewer extruders keeps one enabled",
    "[ProjectInteractor][EnabledExtruders]"
)
{
    presets().set_enabled_extruders(second_only());

    presets().select_printer_config(single_slot_id);
    CHECK(selected_preset().is_extruder_enabled(0));

    presets().select_printer_config(multi_slot_id);
    CHECK(selected_preset().is_extruder_enabled(0));
    CHECK_FALSE(selected_preset().is_extruder_enabled(1));
}

TEST_CASE_METHOD(
    EnabledExtrudersFixture,
    "Print presets follow the enabled extruders of a printer with different nozzles",
    "[ProjectInteractor][EnabledExtruders]"
)
{
    select_two_nozzle_printer();
    const size_t first         = print_count();
    const std::string print_id = select_print_without(1);
    REQUIRE_FALSE(print_id.empty());
    CHECK(presets().has_common_print_preset({true, true}));

    presets().set_enabled_extruders({true, true});

    CHECK(print_count() > 0);
    CHECK(print_count() < first);
    CHECK(selected_preset().print.id != print_id);
    CHECK(selected_preset().has_tool_print_preset(0));
    CHECK(selected_preset().has_tool_print_preset(1));
}

TEST_CASE_METHOD(
    EnabledExtrudersFixture,
    "Merge into an extruder which needs another print preset keeps the merged assignment",
    "[ProjectInteractor][EnabledExtruders]"
)
{
    select_two_nozzle_printer();
    const std::string print_id = select_print_without(1);
    REQUIRE_FALSE(print_id.empty());
    const auto perimeter_extruder = [this]
    { return selected_preset().print.config_box().items.opt("perimeter_extruder").get<int>(); };
    REQUIRE(perimeter_extruder() == 1);

    project_interactor->extruder_interactor().merge_extruders(
        project_interactor->selected_project_id(),
        project_interactor->selected_config_container_id(),
        {{1, 2}},
        {false, true}
    );

    CHECK(selected_preset().print.id != print_id);
    CHECK(perimeter_extruder() == 2);
}

TEST_CASE_METHOD(
    EnabledExtrudersFixture,
    "Merge leaves a disabled extruder without a target as it is",
    "[ProjectInteractor][EnabledExtruders]"
)
{
    select_two_nozzle_printer();

    project_interactor->extruder_interactor().merge_extruders(
        project_interactor->selected_project_id(),
        project_interactor->selected_config_container_id(),
        {},
        {false, true}
    );

    CHECK(selected_preset().enabled_extruders == std::vector<bool>{false, true});
    CHECK(selected_preset().print.config_box().items.opt("perimeter_extruder").get<int>() == 1);
}

TEST_CASE_METHOD(
    EnabledExtrudersFixture,
    "Disabled extruder without a tool print preset survives a 3MF round trip",
    "[ProjectInteractor][EnabledExtruders]"
)
{
    select_two_nozzle_printer();
    const std::string print_id = select_print_without(1);
    REQUIRE_FALSE(print_id.empty());

    load(store_selected_project());

    CHECK(selected_preset().enabled_extruders.empty());
    CHECK(selected_preset().print.id == print_id);
    CHECK(selected_preset().has_tool_print_preset(0));
    CHECK_FALSE(selected_preset().has_tool_print_preset(1));
}

TEST_CASE_METHOD(
    EnabledExtrudersFixture,
    "Extruders which share no print preset get disabled on a printer switch",
    "[ProjectInteractor][EnabledExtruders]"
)
{
    select_two_nozzle_printer();
    presets().set_enabled_extruders({true, true});

    select_two_nozzle_printer(0.8);

    CHECK_FALSE(presets().has_common_print_preset({true, true}));
    CHECK(selected_preset().is_extruder_enabled(0));
    CHECK_FALSE(selected_preset().is_extruder_enabled(1));
    CHECK(disabled_slots == std::vector<size_t>{1});
    CHECK(selected_preset().has_tool_print_preset(0));
    CHECK_FALSE(selected_preset().has_tool_print_preset(1));
}

TEST_CASE_METHOD(
    EnabledExtrudersFixture,
    "Extruders which share no print preset get disabled on project load",
    "[ProjectInteractor][EnabledExtruders]"
)
{
    select_two_nozzle_printer(0.8);
    Slic3r::Domain::ModelObject* object =
        project_interactor->selected_project().model().add_object();
    object->add_instance();
    Slic3r::Biz::Algorithms::ModelObject::
        add_volume(object, Slic3r::Biz::Algorithms::TriangleMesh::make_cube(10., 10., 10.));
    object->object_settings.items.opt("extruder").set(2);
    selected_config_container().mutable_selected_preset().enabled_extruders = {true, true};
    disabled_slots.clear();

    load(store_selected_project());

    CHECK(selected_preset().enabled_extruders == std::vector<bool>{true, false});
    CHECK(disabled_slots == std::vector<size_t>{1});
    CHECK(
        project_interactor->extruder_interactor()
            .used_extruders(
                project_interactor->selected_project_id(),
                project_interactor->selected_config_container_id()
            )
            .at(1)
    );
}

TEST_CASE_METHOD(
    EnabledExtrudersFixture,
    "Project load keeps the extruders its print preset can print",
    "[ProjectInteractor][EnabledExtruders]"
)
{
    select_two_nozzle_printer(0.8, true);
    const std::string print_id = select_print_without(0);
    REQUIRE_FALSE(print_id.empty());
    selected_config_container().mutable_selected_preset().enabled_extruders = {true, true};
    disabled_slots.clear();

    load(store_selected_project());

    CHECK(selected_preset().enabled_extruders == std::vector<bool>{false, true});
    CHECK(disabled_slots == std::vector<size_t>{0});
    CHECK(selected_preset().print.id == print_id);
    const auto& prints = presets().print_presets();
    CHECK(prints.items().at(prints.selected_index()).id == print_id);
}

TEST_CASE_METHOD(
    EnabledExtrudersFixture,
    "Loaded print preset which the enabled extruders cannot print gets replaced",
    "[ProjectInteractor][EnabledExtruders]"
)
{
    select_two_nozzle_printer();
    const std::string print_id = select_print_without(1);
    REQUIRE_FALSE(print_id.empty());
    selected_config_container().mutable_selected_preset().enabled_extruders = {false, true};
    disabled_slots.clear();

    load(store_selected_project());

    CHECK(selected_preset().enabled_extruders == std::vector<bool>{false, true});
    CHECK(disabled_slots.empty());
    CHECK(selected_preset().print.id != print_id);
    CHECK(selected_preset().has_tool_print_preset(1));
}

TEST_CASE_METHOD(
    EnabledExtrudersFixture,
    "Physical printer nozzles are valid, limited or without presets",
    "[ProjectInteractor][EnabledExtruders]"
)
{
    using Slic3r::Biz::Preset::HwConfigValidity;

    select_two_nozzle_printer();
    CHECK(presets().validate_external_hw_config(current_hw_config()) == HwConfigValidity::Valid);

    select_two_nozzle_printer(0.8);
    Slic3r::Domain::Preset::HwPrinterConfig hw_config = current_hw_config();
    CHECK(presets().validate_external_hw_config(hw_config) == HwConfigValidity::NoCommonPrint);

    hw_config.model = {.model = "unknown", .base_model = "unknown"};
    CHECK(presets().validate_external_hw_config(hw_config) == HwConfigValidity::NoPresets);
}

TEST_CASE_METHOD(
    EnabledExtrudersFixture,
    "Any enabled extruders of the test printer share a print preset",
    "[ProjectInteractor][EnabledExtruders]"
)
{
    CHECK(presets().has_common_print_preset(second_only()));
    CHECK(
        presets()
            .has_common_print_preset(std::vector<bool>(selected_preset().materials.size(), true))
    );
}
