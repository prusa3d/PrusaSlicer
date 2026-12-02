#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Mcp/SlicingToolGroup.hpp"
#include "Slic3r/App/Mcp/ToolGroupFixture.hpp"
#include "Slic3r/Domain/PrintStatistics.hpp"

using Slic3r::App::Mcp::SlicingToolGroup;
using Slic3r::Biz::Mcp::CallToolResult;
using Slic3r::Biz::Mcp::ToolOperation;
using Slic3r::Biz::Slicing::StatusCode;

namespace {

struct SlicingToolGroupFixture : Slic3r::App::Mcp::Test::ToolGroupFixture
{
    SlicingToolGroupFixture()
    {
        slicing_tool_group.register_tools(tool_registry);
    }

    /**
     * @brief Puts a result with the print statistics for the selected bed into the cache, as the
     * end of the slicing does.
     */
    void put_sliced_result()
    {
        Slic3r::Biz::Slicing::FDMResult result;
        // The cache drops a result without moves.
        result.moves().emplace_back();
        result.print_statistics = Slic3r::Domain::FullPrintStatistics{};
        put_fdm_result(std::move(result));
    }

    std::shared_ptr<ToolOperation> start_slice()
    {
        return start_tool_operation(tool_registry, "slice", nlohmann::json::object());
    }

    SlicingToolGroup slicing_tool_group{project_interactor};
};

} // namespace

TEST_CASE_METHOD(SlicingToolGroupFixture, "MCP slice refuses a bed that can not be sliced", "[Mcp]")
{
    // Unlike the real presets, the tool print preset of the test CORE One has print values. They
    // are tool overrides of a single tool printer, which the slicer refuses before it finds the
    // bed empty. The SLA test case below checks the empty bed.
    SECTION("a single tool printer with tool overrides")
    {
        const Slic3r::Biz::Mcp::CallToolResult result = call_tool("slice");

        CHECK(result.is_error);
        CHECK(text_of(result).find("The bed can not be sliced.") != std::string::npos);
    }

    SECTION("an unknown bed")
    {
        CHECK(call_tool("slice", {{"bed_id", 12345}}).is_error);
    }
}

// A real SLA result needs objects sliced through the scene, which is checked in the application.
TEST_CASE_METHOD(
    SlicingToolGroupFixture,
    "MCP slice ends on an empty bed of an SLA printer",
    "[Mcp]"
)
{
    select_sla_printer();

    const Slic3r::Biz::Mcp::CallToolResult result = call_tool("slice");

    CHECK(result.is_error);
    CHECK(text_of(result).find("no printable object") != std::string::npos);
}

// The test presets can not slice, so the tests send the states and the result that the slicing
// process would send to the caches.
TEST_CASE_METHOD(SlicingToolGroupFixture, "MCP slice waits until the slicing ends", "[Mcp]")
{
    SECTION("a sliced bed returns its result at once")
    {
        put_sliced_result();
        set_slicing_status(StatusCode::Finished);

        const std::shared_ptr<ToolOperation> tool_operation = start_slice();

        REQUIRE(tool_operation->is_completed());
        const CallToolResult result = wait_for_result(tool_operation);
        INFO(text_of(result));
        REQUIRE_FALSE(result.is_error);
        const nlohmann::json sliced_bed = nlohmann::json::parse(text_of(result));
        CHECK(sliced_bed["status"] == "finished");
        CHECK(sliced_bed.contains("estimated_print_time_seconds"));
    }

    SECTION("a running slicing ends when its result arrives")
    {
        set_slicing_status(StatusCode::Running);
        const std::shared_ptr<ToolOperation> tool_operation = start_slice();
        CHECK_FALSE(tool_operation->is_completed());

        // The result with the G-code comes after the status.
        set_slicing_status(StatusCode::Finished);
        CHECK_FALSE(tool_operation->is_completed());
        put_sliced_result();

        REQUIRE(tool_operation->is_completed());
        const CallToolResult result = wait_for_result(tool_operation);
        INFO(text_of(result));
        REQUIRE_FALSE(result.is_error);
        CHECK(nlohmann::json::parse(text_of(result))["status"] == "finished");
    }

    SECTION("a change of the project interrupts a running slicing")
    {
        set_slicing_status(StatusCode::Running);
        const std::shared_ptr<ToolOperation> tool_operation = start_slice();
        CHECK_FALSE(tool_operation->is_completed());

        set_slicing_status(StatusCode::Modified);

        REQUIRE(tool_operation->is_completed());
        const CallToolResult result = wait_for_result(tool_operation);
        CHECK(result.is_error);
        CHECK(text_of(result).find("the project changed. Call slice again") != std::string::npos);
    }
}

TEST_CASE_METHOD(
    SlicingToolGroupFixture,
    "A cancelled MCP slice leaves running a slicing that it did not start",
    "[Mcp]"
)
{
    set_slicing_status(StatusCode::Running);
    const std::shared_ptr<ToolOperation> tool_operation = start_slice();
    REQUIRE_FALSE(tool_operation->is_completed());

    tool_operation->cancel();

    // A stopped slicing would end the operation only later, with the status that follows the stop.
    REQUIRE(tool_operation->is_completed());
    const CallToolResult result = wait_for_result(tool_operation);
    CHECK(result.is_error);
    CHECK(text_of(result) == "Slicing was cancelled.");
}
