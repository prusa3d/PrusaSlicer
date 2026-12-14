#pragma once

#include <functional>
#include <memory>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "Slic3r/Biz/Mcp/ToolParameter.hpp"

namespace Slic3r::Biz::Mcp {

class ToolOperation;

/**
 * @brief Hints for the client about what a tool does. All of them are sent with every tool, so a
 * client never applies its own default, which the specification sets to true for destructive_hint
 * and open_world_hint. A hint that is not set here is false.
 */
struct ToolAnnotations
{
    bool read_only_hint{false};
    bool destructive_hint{false};
    bool idempotent_hint{false};
    /// True when the tool reaches outside of the application, for example to a printer.
    bool open_world_hint{false};
};

/**
 * @brief Text that a tool returns, for example its result written as JSON or an error message.
 */
struct TextContent
{
    std::string text;
};

/**
 * @brief An image that a tool returns, for example a screenshot.
 */
struct ImageContent
{
    /// The bytes of the encoded image file, not text. The server sends them as base64.
    std::string bytes;
    /// The media type of the file, for example image/png.
    std::string mime_type;
};

/**
 * @brief One block of the content of a tool result, of the kinds that the tools return.
 */
using ContentBlock = std::variant<TextContent, ImageContent>;

/**
 * @brief The result of a tool, with the members of the tool result of the specification.
 */
struct CallToolResult
{
    /**
     * @brief Makes a successful result whose content is the given value written as JSON.
     */
    static CallToolResult success(const nlohmann::json& value);

    /**
     * @brief Makes an error result whose content is the given message.
     */
    static CallToolResult error(std::string message);

    std::vector<ContentBlock> content;
    bool is_error{false};
};

/**
 * @brief Runs a tool that finishes at once. The arguments already passed validate_arguments().
 */
using SynchronousToolHandler = std::function<CallToolResult(const nlohmann::json& arguments)>;

/**
 * @brief Starts a tool that finishes later. The tool reports through the tool operation.
 */
using AsynchronousToolHandler = std::function<
    void(const nlohmann::json& arguments, const std::shared_ptr<ToolOperation>& tool_operation)>;

using ToolHandler = std::variant<SynchronousToolHandler, AsynchronousToolHandler>;

struct Tool
{
    /// Permanent identifier, 1 to 64 characters from a to z, 0 to 9 and underscore.
    std::string name;
    std::string title;
    std::string description;
    ToolParameters parameters;
    ToolAnnotations annotations;
    ToolHandler handler;
};

} // namespace Slic3r::Biz::Mcp
