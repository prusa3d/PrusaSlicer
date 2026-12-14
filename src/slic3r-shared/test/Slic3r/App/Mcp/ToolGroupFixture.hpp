#pragma once

#include <chrono>
#include <thread>

#include <boost/nowide/filesystem.hpp>
#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/FDMResultCache.hpp"
#include "Slic3r/Biz/IUndoProvider.hpp"
#include "Slic3r/Biz/Mcp/ToolOperation.hpp"
#include "Slic3r/Biz/Mcp/ToolRegistry.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/SecretStoreDummy.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"
#include "Slic3r/Biz/StatusCache.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/ScopedThreadDispatcher.hpp"
#include "Slic3r/TestUtils/TestData.hpp"

namespace Slic3r::App::Mcp::Test {

struct RecordingUndoProvider final : Biz::IUndoProvider
{
    void take_snapshot(const Biz::UndoSnapshotType type) override
    {
        snapshot_types.push_back(type);
    }

    void select_snapshot(Biz::UndoSnapshotSelection::Variant snapshot_variant) override
    {
        selected_snapshots.push_back(std::move(snapshot_variant));
    }

    bool is_undo_possible() const override
    {
        return !snapshot_types.empty();
    }

    bool is_redo_possible() const override
    {
        return !selected_snapshots.empty();
    }

    bool is_restoring_snapshot() const override
    {
        return false;
    }

    std::vector<Biz::UndoSnapshotType> snapshot_types;
    std::vector<Biz::UndoSnapshotSelection::Variant> selected_snapshots;
};

/**
 * @brief An application without a window, with one empty project, to run tools against.
 */
struct ToolGroupFixture
{
    ToolGroupFixture()
    {
        boost::nowide::nowide_filesystem();
        Biz::Platform::PlatformServices::instance().set_secret_store(
            std::make_unique<Biz::SecretStoreDummy>()
        );
        Slic3r::set_data_dir(Tests::get_datadir().string());
        project_interactor.preset_interactor().load_preset_bundle(
            Biz::Preset::IO::BundlePaths::make_test_runtime(Tests::get_datadir())
        );

        std::unique_ptr<RecordingUndoProvider> owned_undo_provider =
            std::make_unique<RecordingUndoProvider>();
        undo_provider = owned_undo_provider.get();
        project_interactor.set_undo_provider(std::move(owned_undo_provider));

        project_interactor.new_project();
        // The application gives the new bed its slicing status before any tool runs.
        dispatcher.dispatch_enqueued();
    }

    /**
     * @brief Switches the selected printer group to the SLA printer of the test presets, as the
     * sidebar does.
     */
    void select_sla_printer()
    {
        Biz::Preset::PresetInteractor& preset_interactor = project_interactor.preset_interactor();
        const Biz::Preset::PresetItemObservableList& printer_models =
            preset_interactor.printer_configs();
        for (std::size_t index = 0; index < printer_models.items().size(); ++index) {
            // A copy, because the selection fills the list again.
            const std::string printer_model_id =
                printer_models.items().at(index).hw_printer_config_id;
            if (workbench.preset_bundle().printer_configs.at(printer_model_id).technology
                == Domain::PrinterTechnology::SLA)
            {
                preset_interactor.select_printer_config(printer_model_id, {}, true);
                dispatcher.dispatch_enqueued();
                REQUIRE(
                    preset_interactor.selected_printer_preset().technology()
                    == Domain::PrinterTechnology::SLA
                );
                return;
            }
        }

        FAIL("The test presets have no SLA printer.");
    }

    /**
     * @brief Gives the selected bed a slicing status, as the slicing process does.
     */
    void set_slicing_status(const Biz::Slicing::StatusCode status_code)
    {
        project_interactor.status_cache().on_status_changed(
            Biz::Slicing::StatusUpdate{.code = status_code},
            project_interactor.selected_bed_slicing_id()
        );
    }

    /**
     * @brief Puts a result of the slicer for the selected bed into the cache, as the slicing
     * process does.
     */
    void put_fdm_result(Biz::Slicing::FDMResult result)
    {
        project_interactor.fdm_result_cache()
            .on_fdm_result_changed(std::move(result), project_interactor.selected_bed_slicing_id());
    }

    /**
     * @brief Calls a registered tool like the server does and waits for its result.
     */
    Biz::Mcp::CallToolResult call_tool(
        const std::string& tool_name,
        const nlohmann::json& arguments         = nlohmann::json::object(),
        const std::chrono::seconds wait_timeout = std::chrono::seconds(60)
    )
    {
        const Biz::Mcp::Tool* tool = tool_registry.find_tool(tool_name);
        REQUIRE(tool != nullptr);

        const tl::expected<nlohmann::json, std::string> validated_arguments =
            Biz::Mcp::validate_arguments(tool->parameters, arguments);
        if (!validated_arguments.has_value()) {
            return Biz::Mcp::CallToolResult::error(validated_arguments.error());
        }

        if (const Biz::Mcp::SynchronousToolHandler* handler =
                std::get_if<Biz::Mcp::SynchronousToolHandler>(&tool->handler))
        {
            return (*handler)(*validated_arguments);
        }

        return wait_for_result(
            start_tool_operation(tool_registry, tool_name, arguments),
            wait_timeout
        );
    }

    /**
     * @brief Starts a tool that completes later, from the given registry, and does not wait.
     */
    static std::shared_ptr<Biz::Mcp::ToolOperation> start_tool_operation(
        const Biz::Mcp::ToolRegistry& registry,
        const std::string& tool_name,
        const nlohmann::json& arguments
    )
    {
        const Biz::Mcp::Tool* tool = registry.find_tool(tool_name);
        REQUIRE(tool != nullptr);
        const tl::expected<nlohmann::json, std::string> validated_arguments =
            Biz::Mcp::validate_arguments(tool->parameters, arguments);
        REQUIRE(validated_arguments.has_value());

        const std::shared_ptr<Biz::Mcp::ToolOperation> tool_operation =
            std::make_shared<Biz::Mcp::ToolOperation>(1, tool_name);
        REQUIRE(tool_operation->try_start());
        std::get<
            Biz::Mcp::AsynchronousToolHandler>(tool->handler)(*validated_arguments, tool_operation);
        return tool_operation;
    }

    /**
     * @brief Runs the work of the main thread until the operation is completed.
     */
    Biz::Mcp::CallToolResult wait_for_result(
        const std::shared_ptr<Biz::Mcp::ToolOperation>& tool_operation,
        const std::chrono::seconds wait_timeout = std::chrono::seconds(60)
    )
    {
        const std::chrono::steady_clock::time_point deadline =
            std::chrono::steady_clock::now() + wait_timeout;
        while (!tool_operation->is_completed() && std::chrono::steady_clock::now() < deadline) {
            dispatcher.dispatch_enqueued();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }

        REQUIRE(tool_operation->is_completed());
        return *tool_operation->subscribe({}).result;
    }

    /**
     * @brief Calls a tool that must succeed and returns its result as JSON.
     */
    nlohmann::json call_tool_for_json(
        const std::string& tool_name,
        const nlohmann::json& arguments = nlohmann::json::object()
    )
    {
        const Biz::Mcp::CallToolResult result = call_tool(tool_name, arguments);
        INFO(text_of(result));
        REQUIRE_FALSE(result.is_error);
        return nlohmann::json::parse(text_of(result));
    }

    /**
     * @brief Returns the text of the first content block, which every result of a tool has.
     */
    static const std::string& text_of(const Biz::Mcp::CallToolResult& result)
    {
        REQUIRE_FALSE(result.content.empty());
        REQUIRE(std::holds_alternative<Biz::Mcp::TextContent>(result.content.front()));
        return std::get<Biz::Mcp::TextContent>(result.content.front()).text;
    }

    Domain::Workbench workbench;
    Platform::StdMainThreadDispatcher dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{dispatcher};
    Tests::JobManagerScope job_manager_scope{dispatcher};
    Slic3r::Test::MockThumbnailImageGenerator thumbnail_image_generator;
    Biz::ProjectInteractor project_interactor{workbench, dispatcher, thumbnail_image_generator};
    /// Owned by the project interactor.
    RecordingUndoProvider* undo_provider{nullptr};
    Biz::Mcp::ToolRegistry tool_registry;
    /// The queue must be empty before the project interactor is destroyed.
    Tests::ScopedThreadDispatcher thread_dispatcher{dispatcher};
};

} // namespace Slic3r::App::Mcp::Test
