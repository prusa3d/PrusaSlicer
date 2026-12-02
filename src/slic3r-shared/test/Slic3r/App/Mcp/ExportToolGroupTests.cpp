#include <string>

#include <catch2/catch_test_macros.hpp>

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>

#include "Slic3r/App/Mcp/ExportToolGroup.hpp"
#include "Slic3r/App/Mcp/ToolGroupFixture.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

using Slic3r::App::Mcp::ExportToolGroup;

namespace {

struct ExportToolGroupFixture : Slic3r::App::Mcp::Test::ToolGroupFixture
{
    ExportToolGroupFixture()
    {
        export_tool_group.register_tools(tool_registry);
    }

    std::string
    call_refused_export(const boost::filesystem::path& path, const bool overwrite = false)
    {
        const Slic3r::Biz::Mcp::CallToolResult result =
            call_tool("export_gcode", {{"path", path.string()}, {"overwrite", overwrite}});
        CHECK(result.is_error);
        return text_of(result);
    }

    Tests::TestTempDir temporary_directory;
    ExportToolGroup export_tool_group{
        project_interactor,
        Slic3r::Biz::Platform::PlatformServices::instance().job_manager()
    };
};

} // namespace

TEST_CASE_METHOD(ExportToolGroupFixture, "MCP export_gcode refuses a wrong destination", "[Mcp]")
{
    const boost::filesystem::path directory = temporary_directory.path();

    SECTION("a path that is not absolute")
    {
        CHECK(call_refused_export("model.gcode") == "The path must be absolute.");
    }

    SECTION("a file with another extension")
    {
        CHECK(
            call_refused_export(directory / "model.txt")
            == "The file must have the extension .gcode or .bgcode."
        );
    }

    SECTION("a folder that does not exist")
    {
        CHECK(
            call_refused_export(directory / "missing" / "model.gcode")
            == "The folder " + (directory / "missing").string() + " does not exist."
        );
    }

    SECTION("a file that exists, even when it may be replaced, because the bed is not sliced")
    {
        const boost::filesystem::path existing_file = directory / "model.gcode";
        boost::nowide::ofstream(existing_file.string()) << "G1";

        CHECK(
            call_refused_export(existing_file)
            == "The file already exists. Call the tool again with overwrite set to true to "
               "replace it."
        );
        CHECK(
            call_refused_export(existing_file, true)
            == "The bed is not sliced. Call the slice tool first."
        );
        CHECK(boost::filesystem::file_size(existing_file) == 2);
    }

    SECTION("a bed that is not sliced")
    {
        CHECK(
            call_refused_export(directory / "model.bgcode")
            == "The bed is not sliced. Call the slice tool first."
        );
    }
}

TEST_CASE_METHOD(
    ExportToolGroupFixture,
    "MCP export_gcode refuses the bed of an SLA printer",
    "[Mcp]"
)
{
    select_sla_printer();

    const Slic3r::Biz::Mcp::CallToolResult result =
        call_tool("export_gcode", {{"path", (temporary_directory.path() / "model.sl1").string()}});

    CHECK(result.is_error);
    CHECK(text_of(result).find("Call export_sla_archive") != std::string::npos);
}

TEST_CASE_METHOD(
    ExportToolGroupFixture,
    "MCP export_sla_archive refuses a wrong bed or destination",
    "[Mcp]"
)
{
    const boost::filesystem::path directory = temporary_directory.path();

    SECTION("the bed of an FDM printer")
    {
        const Slic3r::Biz::Mcp::CallToolResult result =
            call_tool("export_sla_archive", {{"path", (directory / "model.sl1").string()}});

        CHECK(result.is_error);
        CHECK(text_of(result).find("Call export_gcode") != std::string::npos);
    }

    SECTION("the bed of an SLA printer with a wrong file or without slicing")
    {
        select_sla_printer();

        CHECK(
            text_of(
                call_tool("export_sla_archive", {{"path", (directory / "model.gcode").string()}})
            )
            == "The file must have the extension .sl1 or .sl1s."
        );
        CHECK(
            text_of(
                call_tool("export_sla_archive", {{"path", (directory / "model.sl1s").string()}})
            )
            == "The bed is not sliced. Call the slice tool first."
        );
    }
}
