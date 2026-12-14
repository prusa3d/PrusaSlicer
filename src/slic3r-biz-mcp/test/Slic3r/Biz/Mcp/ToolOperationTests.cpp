#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/Mcp/ToolOperation.hpp"

using namespace Slic3r::Biz::Mcp;

namespace {

/**
 * @brief Returns the text of the first content block, which every result of a tool has.
 */
const std::string& text_of(const CallToolResult& result)
{
    REQUIRE_FALSE(result.content.empty());
    REQUIRE(std::holds_alternative<TextContent>(result.content.front()));
    return std::get<TextContent>(result.content.front()).text;
}

struct RecordingObserver : IToolOperationObserver
{
    void on_tool_operation_progress(const ToolProgress& progress) override
    {
        progress_values.push_back(progress.progress);
    }

    void on_tool_operation_completed(const CallToolResult& result) override
    {
        results.push_back(text_of(result));
    }

    std::vector<double> progress_values;
    std::vector<std::string> results;
};

} // namespace

TEST_CASE("MCP tool operation delivers progress and only the first result", "[Mcp]")
{
    ToolOperation tool_operation{1, "slice"};
    const std::shared_ptr<RecordingObserver> observer = std::make_shared<RecordingObserver>();
    const ToolOperationSnapshot snapshot              = tool_operation.subscribe(observer);
    CHECK_FALSE(snapshot.result.has_value());

    REQUIRE(tool_operation.try_start());
    tool_operation.report_progress(ToolProgress{.progress = 10.0});
    CHECK(tool_operation.complete(CallToolResult::error("first")));
    CHECK_FALSE(tool_operation.complete(CallToolResult::error("second")));
    tool_operation.report_progress(ToolProgress{.progress = 20.0});

    CHECK(tool_operation.is_completed());
    CHECK(observer->progress_values == std::vector<double>{10.0});
    CHECK(observer->results == std::vector<std::string>{"first"});
}

TEST_CASE("MCP tool operation gives the result to an observer that subscribes late", "[Mcp]")
{
    ToolOperation tool_operation{1, "slice"};
    tool_operation.report_progress(ToolProgress{.progress = 30.0});
    tool_operation.complete(CallToolResult::error("done"));

    const std::shared_ptr<RecordingObserver> observer = std::make_shared<RecordingObserver>();
    const ToolOperationSnapshot snapshot              = tool_operation.subscribe(observer);

    REQUIRE(snapshot.result.has_value());
    CHECK(text_of(*snapshot.result) == "done");
    REQUIRE(snapshot.latest_progress.has_value());
    CHECK(snapshot.latest_progress->progress == 30.0);
    CHECK(observer->results.empty());
}

TEST_CASE("MCP tool operation that is cancelled before it starts never starts", "[Mcp]")
{
    ToolOperation tool_operation{1, "slice"};
    tool_operation.cancel();

    CHECK(tool_operation.is_completed());
    CHECK_FALSE(tool_operation.try_start());
}

TEST_CASE("MCP tool operation runs its cancellation handler once", "[Mcp]")
{
    ToolOperation tool_operation{1, "slice"};
    REQUIRE(tool_operation.try_start());

    int cancellation_handler_call_count = 0;
    tool_operation.set_cancellation_handler(
        [&cancellation_handler_call_count]() { ++cancellation_handler_call_count; }
    );
    tool_operation.cancel();
    tool_operation.cancel();

    CHECK(cancellation_handler_call_count == 1);
    CHECK(tool_operation.is_cancellation_requested());
    CHECK_FALSE(tool_operation.is_completed());
}

TEST_CASE("MCP tool operation that started can not be abandoned", "[Mcp]")
{
    ToolOperation tool_operation{1, "slice"};
    REQUIRE(tool_operation.try_start());

    CHECK_FALSE(tool_operation.complete_if_not_started(CallToolResult::error("busy")));
    CHECK_FALSE(tool_operation.is_completed());
}
