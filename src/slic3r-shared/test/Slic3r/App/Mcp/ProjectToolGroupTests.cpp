#include <catch2/catch_test_macros.hpp>

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>
#include <fmt/format.h>

#include "Slic3r/App/Mcp/ProjectToolGroup.hpp"
#include "Slic3r/App/Mcp/ToolGroupFixture.hpp"
#include "Slic3r/App/ProjectSaver.hpp"
#include "Slic3r/App/ThumbnailStore.hpp"
#include "Slic3r/Biz/Algorithms/BoundingBox.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

using Slic3r::App::Mcp::ProjectToolGroup;
using Slic3r::Biz::Mcp::CallToolResult;
using Slic3r::Biz::Mcp::ToolOperation;

namespace {

struct ProjectToolGroupFixture : Slic3r::App::Mcp::Test::ToolGroupFixture
{
    ProjectToolGroupFixture()
    {
        project_tool_group.register_tools(tool_registry);
    }

    std::size_t object_count() const
    {
        return project_interactor.selected_project().model().objects.size();
    }

    boost::filesystem::path write_cube(const double edge, const double offset_x = 0.0, const double offset_y = 0.0)
    {
        const boost::filesystem::path cube_file =
            temporary_directory.path() / fmt::format("cube_{}_{}_{}.obj", edge, offset_x, offset_y);
        boost::nowide::ofstream cube(cube_file);
        cube << fmt::format(
            "v {1} {2} 0\nv {1} {3} 0\nv {0} {3} 0\nv {0} {2} 0\n"
            "v {1} {2} {4}\nv {0} {2} {4}\nv {0} {3} {4}\nv {1} {3} {4}\n"
            "f 1 2 3\nf 1 3 4\nf 5 6 7\nf 5 7 8\nf 1 5 8\nf 1 8 2\n"
            "f 2 8 7\nf 2 7 3\nf 3 7 6\nf 3 6 4\nf 5 1 4\nf 5 4 6\n",
            offset_x,
            offset_x + edge,
            offset_y + edge,
            offset_y,
            edge
        );
        return cube_file;
    }

    double first_object_height() const
    {
        const Slic3r::Domain::ModelObject& object =
            *project_interactor.selected_project().model().objects.front();
        return Slic3r::Biz::Algorithms::BoundingBox::
            sizes(Slic3r::Biz::Algorithms::ModelObject::raw_bounding_box(object))
                .z();
    }

    /**
     * @brief Saves a project with the models of the test file and selects a new empty project.
     */
    boost::filesystem::path save_imported_project()
    {
        call_tool_for_json("import_models", {{"paths", {project_file.string()}}});
        const boost::filesystem::path saved_file = temporary_directory.path() / "saved.3mf";
        call_tool_for_json("save_project", {{"path", saved_file.string()}});
        call_tool_for_json("new_project");
        return saved_file;
    }

    const boost::filesystem::path project_file = Tests::get_datadir() / "fdm_roundtrip1.3mf";
    Tests::TestTempDir temporary_directory;
    Slic3r::App::ThumbnailStore thumbnail_store{project_interactor};
    Slic3r::App::ProjectSaver project_saver{project_interactor, thumbnail_store};
    Slic3r::Biz::Platform::JobManager::JobManager& job_manager =
        Slic3r::Biz::Platform::PlatformServices::instance().job_manager();
    ProjectToolGroup project_tool_group{project_interactor, project_saver, job_manager};
};

} // namespace

TEST_CASE_METHOD(ProjectToolGroupFixture, "MCP import_models adds the models of a file", "[Mcp]")
{
    const nlohmann::json imported_models =
        call_tool_for_json("import_models", {{"paths", {project_file.string()}}});

    CHECK_FALSE(imported_models["object_ids"].empty());
    CHECK(object_count() > 0);
    CHECK(
        undo_provider->snapshot_types
        == std::vector<Slic3r::Biz::UndoSnapshotType>{Slic3r::Biz::UndoSnapshotType::AddObject}
    );
}

TEST_CASE_METHOD(
    ProjectToolGroupFixture,
    "MCP import_models handles meshes with coordinates exceeding scaled int32 range",
    "[Mcp]"
)
{
    const std::string far_model = write_cube(20., 2150., 350.).string();
    const nlohmann::json imported_models =
        call_tool_for_json("import_models", {{"paths", {far_model}}});

    CHECK(imported_models["object_ids"].size() == 1);
    CHECK(object_count() == 1);
}

TEST_CASE_METHOD(
    ProjectToolGroupFixture,
    "MCP import_models converts a model in meters only when it is told to",
    "[Mcp]"
)
{
    const std::string small_model = write_cube(0.02).string();

    SECTION("without the argument the model stays as it is and the question is reported")
    {
        const nlohmann::json imported_models =
            call_tool_for_json("import_models", {{"paths", {small_model}}});

        REQUIRE(imported_models["messages"].size() == 1);
        CHECK(imported_models["messages"][0]["kind"] == "question");
        CHECK(first_object_height() < 1.);
    }

    SECTION("with the argument the model is converted and nothing is asked")
    {
        const nlohmann::json imported_models = call_tool_for_json(
            "import_models",
            {{"paths", {small_model}}, {"convert_units", true}}
        );

        CHECK_FALSE(imported_models.contains("messages"));
        CHECK(first_object_height() > 19.);
    }
}

TEST_CASE_METHOD(
    ProjectToolGroupFixture,
    "MCP import_models reports a file that could not be loaded",
    "[Mcp]"
)
{
    const boost::filesystem::path broken_model = temporary_directory.path() / "broken.obj";
    boost::nowide::ofstream(broken_model) << "this is not a model";
    const std::string good_model = write_cube(20.).string();

    SECTION("next to a file that was loaded")
    {
        const nlohmann::json imported_models =
            call_tool_for_json("import_models", {{"paths", {good_model, broken_model.string()}}});

        CHECK(imported_models["object_ids"].size() == 1);
        REQUIRE(imported_models["messages"].size() == 1);
        CHECK(imported_models["messages"][0]["kind"] == "error");
    }

    SECTION("alone")
    {
        const CallToolResult result =
            call_tool("import_models", {{"paths", {broken_model.string()}}});

        CHECK(result.is_error);
        CHECK(text_of(result).find("broken.obj") != std::string::npos);
        CHECK(object_count() == 0);
    }
}

TEST_CASE_METHOD(
    ProjectToolGroupFixture,
    "MCP open_project returns what the application would say in a dialog",
    "[Mcp]"
)
{
    // A file from another slicer has no settings of PrusaSlicer.
    const boost::filesystem::path foreign_file =
        Tests::get_datadir() / "test_3mf" / "production_ext.3mf";

    const nlohmann::json opened_project =
        call_tool_for_json("open_project", {{"path", foreign_file.string()}});

    REQUIRE(opened_project["messages"].size() == 1);
    CHECK(opened_project["messages"][0]["kind"] == "information");
    CHECK_FALSE(opened_project["messages"][0]["text"].get<std::string>().empty());
    CHECK(object_count() > 0);
}

TEST_CASE_METHOD(ProjectToolGroupFixture, "MCP save_project writes the project to a file", "[Mcp]")
{
    call_tool_for_json("import_models", {{"paths", {project_file.string()}}});
    const boost::filesystem::path saved_file = temporary_directory.path() / "saved.3mf";

    SECTION("a project without a file needs a path")
    {
        CHECK(call_tool("save_project").is_error);
    }

    SECTION("it saves to the given path and then again without a path")
    {
        call_tool_for_json("save_project", {{"path", saved_file.string()}});
        REQUIRE(boost::filesystem::exists(saved_file));
        CHECK(boost::filesystem::file_size(saved_file) > 0);

        CHECK_FALSE(call_tool("save_project").is_error);
    }

    SECTION("it does not replace another file unless it is asked to")
    {
        boost::filesystem::copy_file(project_file, saved_file);

        const CallToolResult refusal = call_tool("save_project", {{"path", saved_file.string()}});
        CHECK(refusal.is_error);
        CHECK(text_of(refusal).find("overwrite set to true") != std::string::npos);
        CHECK(
            boost::filesystem::file_size(saved_file) == boost::filesystem::file_size(project_file)
        );
        CHECK_FALSE(
            call_tool("save_project", {{"path", saved_file.string()}, {"overwrite", true}}).is_error
        );
    }

    SECTION("it refuses a wrong destination")
    {
        const boost::filesystem::path directory = temporary_directory.path();
        CHECK(call_tool("save_project", {{"path", "saved.3mf"}}).is_error);
        CHECK(call_tool("save_project", {{"path", (directory / "saved.stl").string()}}).is_error);
        CHECK(call_tool("save_project", {{"path", (directory / "missing" / "saved.3mf").string()}})
                  .is_error);
    }
}

TEST_CASE_METHOD(ProjectToolGroupFixture, "MCP project tools refuse a wrong input file", "[Mcp]")
{
    const std::string missing_file = (temporary_directory.path() / "missing.3mf").string();

    CHECK(call_tool("open_project", {{"path", missing_file}}).is_error);
    CHECK(call_tool("open_project", {{"path", "project.3mf"}}).is_error);
    CHECK(call_tool("import_models", {{"paths", {missing_file}}}).is_error);

    const CallToolResult model_file_result =
        call_tool("open_project", {{"path", write_cube(20.).string()}});
    CHECK(model_file_result.is_error);
    CHECK(text_of(model_file_result).find("Use import_models") != std::string::npos);
    CHECK(object_count() == 0);
}

TEST_CASE_METHOD(
    ProjectToolGroupFixture,
    "MCP import_models stops the loading when it is cancelled",
    "[Mcp]"
)
{
    // The loading job waits until the main thread takes its question about the units.
    const std::shared_ptr<ToolOperation> tool_operation = start_tool_operation(
        tool_registry,
        "import_models",
        {{"paths", {write_cube(0.02).string()}}}
    );
    tool_operation->cancel();

    const CallToolResult result = wait_for_result(tool_operation);
    CHECK(result.is_error);
    CHECK(text_of(result).find("cancelled") != std::string::npos);
    CHECK(object_count() == 0);
}

TEST_CASE_METHOD(
    ProjectToolGroupFixture,
    "MCP open_project stops the loading when it is cancelled",
    "[Mcp]"
)
{
    const boost::filesystem::path saved_file = save_imported_project();

    // The job reads the file for much longer than the cancel takes to reach it.
    const std::shared_ptr<ToolOperation> tool_operation =
        start_tool_operation(tool_registry, "open_project", {{"path", saved_file.string()}});
    tool_operation->cancel();

    const CallToolResult result = wait_for_result(tool_operation);
    CHECK(result.is_error);
    CHECK(text_of(result).find("cancelled") != std::string::npos);
    CHECK(object_count() == 0);
}

TEST_CASE_METHOD(
    ProjectToolGroupFixture,
    "MCP open_project reports the progress of the loading",
    "[Mcp]"
)
{
    const boost::filesystem::path saved_file = save_imported_project();

    const std::shared_ptr<ToolOperation> tool_operation =
        start_tool_operation(tool_registry, "open_project", {{"path", saved_file.string()}});
    CHECK_FALSE(wait_for_result(tool_operation).is_error);

    const std::optional<Slic3r::Biz::Mcp::ToolProgress> progress =
        tool_operation->subscribe({}).latest_progress;
    REQUIRE(progress.has_value());
    CHECK(progress->total == 100.);
    CHECK(progress->progress > 0.);
    CHECK(progress->progress <= 100.);
    // The last stage of the job adds the read project to the application.
    CHECK(progress->message == "Adding saved.3mf to the scene");
}

TEST_CASE_METHOD(
    ProjectToolGroupFixture,
    "MCP open_project ends with its own project when another project is made meanwhile",
    "[Mcp]"
)
{
    const boost::filesystem::path saved_file = save_imported_project();

    const std::shared_ptr<ToolOperation> tool_operation =
        start_tool_operation(tool_registry, "open_project", {{"path", saved_file.string()}});
    project_interactor.new_project();

    const CallToolResult result = wait_for_result(tool_operation);
    INFO(text_of(result));
    REQUIRE_FALSE(result.is_error);
    CHECK(nlohmann::json::parse(text_of(result))["file_path"] == saved_file.string());
    CHECK(project_interactor.selected_project().loaded_file_path() == saved_file);
}

TEST_CASE_METHOD(
    ProjectToolGroupFixture,
    "MCP open_project tells why a project could not be opened",
    "[Mcp]"
)
{
    const boost::filesystem::path broken_project = temporary_directory.path() / "broken.3mf";
    boost::nowide::ofstream(broken_project) << "this is not a project";

    const CallToolResult result = call_tool("open_project", {{"path", broken_project.string()}});

    CHECK(result.is_error);
    CHECK(text_of(result).find("Loading file failed") != std::string::npos);
}

TEST_CASE_METHOD(
    ProjectToolGroupFixture,
    "MCP open_project refuses another project while one is being opened",
    "[Mcp]"
)
{
    const boost::filesystem::path saved_file = save_imported_project();
    const std::shared_ptr<ToolOperation> tool_operation =
        start_tool_operation(tool_registry, "open_project", {{"path", saved_file.string()}});

    const CallToolResult second_result = call_tool("open_project", {{"path", saved_file.string()}});

    CHECK(second_result.is_error);
    CHECK_FALSE(wait_for_result(tool_operation).is_error);
    CHECK(workbench.projects().size() == 2);
}

TEST_CASE_METHOD(
    ProjectToolGroupFixture,
    "MCP open_project and import_models end their operations after the group is destroyed",
    "[Mcp]"
)
{
    const boost::filesystem::path saved_file = save_imported_project();
    Slic3r::Biz::Mcp::ToolRegistry other_tool_registry;
    std::unique_ptr<ProjectToolGroup> other_tool_group =
        std::make_unique<ProjectToolGroup>(project_interactor, project_saver, job_manager);
    other_tool_group->register_tools(other_tool_registry);

    const std::shared_ptr<ToolOperation> open_operation =
        start_tool_operation(other_tool_registry, "open_project", {{"path", saved_file.string()}});
    const std::shared_ptr<ToolOperation> import_operation = start_tool_operation(
        other_tool_registry,
        "import_models",
        {{"paths", {write_cube(20.).string()}}}
    );
    other_tool_group.reset();

    CHECK_FALSE(wait_for_result(open_operation).is_error);
    CHECK_FALSE(wait_for_result(import_operation).is_error);
}
