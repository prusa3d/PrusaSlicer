#include "JsonRpc.hpp"

#include <boost/beast/core/detail/base64.hpp>

namespace Slic3r::Biz::Mcp::JsonRpc {

std::optional<std::string> find_string(const nlohmann::json& object, const std::string_view key)
{
    const nlohmann::json::const_iterator value_iterator = object.find(key);
    if (value_iterator == object.end() || !value_iterator->is_string()) {
        return std::nullopt;
    }

    return value_iterator->get<std::string>();
}

namespace {

bool is_request_id(const nlohmann::json& id)
{
    return id.is_string() || id.is_number_integer();
}

/**
 * @brief Tells whether the arrays and objects of a text nest deeper than the given depth.
 * It only counts the brackets outside of strings, so it is meant for a text that may be JSON.
 */
bool is_nested_deeper_than(const std::string_view text, const std::size_t max_depth)
{
    std::size_t depth = 0;
    bool is_in_string = false;
    bool is_escaped   = false;
    for (const char character : text) {
        if (is_in_string) {
            if (is_escaped) {
                is_escaped = false;
            } else if (character == '\\') {
                is_escaped = true;
            } else if (character == '"') {
                is_in_string = false;
            }

            continue;
        }

        if (character == '"') {
            is_in_string = true;
        } else if (character == '[' || character == '{') {
            ++depth;
            if (depth > max_depth) {
                return true;
            }
        } else if ((character == ']' || character == '}') && depth > 0) {
            --depth;
        }
    }

    return false;
}

/**
 * @brief Describes a message that is an object but not a valid request or notification.
 *
 * @param message The message, whose params are moved out.
 */
InvalidMessage make_invalid_message(nlohmann::json& message, std::string error_message)
{
    InvalidMessage invalid_message{
        .error_code    = ErrorCode::InvalidRequest,
        .error_message = std::move(error_message),
    };
    // Like the reference implementation, only a message with a method can be meant as a request.
    const nlohmann::json::const_iterator id_iterator = message.find("id");
    if (find_string(message, "method").has_value()
        && id_iterator != message.end()
        && is_request_id(*id_iterator))
    {
        invalid_message.readable_request_id = *id_iterator;
    }

    const nlohmann::json::iterator params_iterator = message.find("params");
    if (params_iterator != message.end()) {
        invalid_message.params = std::move(*params_iterator);
    }

    return invalid_message;
}

} // namespace

tl::expected<JsonRpcMessage, InvalidMessage> parse_message(const std::string_view text)
{
    // The parser and the destructor of a value need no stack for its depth, but a copy, a
    // comparison or a dump of it recurse. So a deeper message is refused like a text that is not
    // JSON, before anything on any thread can copy or write it.
    if (is_nested_deeper_than(text, max_message_depth)) {
        return tl::unexpected(
            InvalidMessage{.error_code = ErrorCode::ParseError, .error_message = "Parse error"}
        );
    }

    nlohmann::json message = nlohmann::json::parse(text, nullptr, false);
    if (message.is_discarded()) {
        return tl::unexpected(
            InvalidMessage{.error_code = ErrorCode::ParseError, .error_message = "Parse error"}
        );
    }

    if (!message.is_object()) {
        return tl::unexpected(
            InvalidMessage{
                .error_code    = ErrorCode::InvalidRequest,
                .error_message = "Invalid request"
            }
        );
    }

    const std::optional<std::string> method = find_string(message, "method");
    if (find_string(message, "jsonrpc") != "2.0" || !method.has_value()) {
        return tl::unexpected(make_invalid_message(message, "Invalid request"));
    }

    const nlohmann::json::const_iterator id_iterator = message.find("id");
    if (id_iterator != message.end() && !is_request_id(*id_iterator)) {
        return tl::unexpected(make_invalid_message(message, "Invalid request id"));
    }

    // Moved out of the message and not copied, because a copy recurses as deep as the value nests.
    nlohmann::json params                          = nlohmann::json::object();
    const nlohmann::json::iterator params_iterator = message.find("params");
    if (params_iterator != message.end()) {
        params = std::move(*params_iterator);
    }

    if (id_iterator == message.end()) {
        return JsonRpcNotification{.method = *method, .params = std::move(params)};
    }

    return JsonRpcRequest{.id = *id_iterator, .method = *method, .params = std::move(params)};
}

std::string serialize(const nlohmann::json& message)
{
    return message.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

Response make_error_response(
    const ResponseStatus status,
    const nlohmann::json& request_id,
    const ErrorCode error_code,
    const std::string& error_message,
    const nlohmann::json& error_data
)
{
    nlohmann::json error = nlohmann::json::object();
    error["code"]        = static_cast<int>(error_code);
    error["message"]     = error_message;
    if (!error_data.is_null()) {
        error["data"] = error_data;
    }

    nlohmann::json message = nlohmann::json::object();
    message["jsonrpc"]     = "2.0";
    message["id"]          = request_id;
    message["error"]       = std::move(error);
    return Response{.status = status, .body = serialize(message)};
}

Response make_result_response(const nlohmann::json& request_id, nlohmann::json result)
{
    nlohmann::json message = nlohmann::json::object();
    message["jsonrpc"]     = "2.0";
    message["id"]          = request_id;
    message["result"]      = std::move(result);
    return Response{.status = ResponseStatus::Ok, .body = serialize(message)};
}

namespace {

namespace base64 = boost::beast::detail::base64;

/**
 * @brief Encodes bytes as base64 text with padding, the form that JSON carries binary data in.
 */
std::string encode_base64(const std::string_view bytes)
{
    std::string text(base64::encoded_size(bytes.size()), '\0');
    text.resize(base64::encode(text.data(), bytes.data(), bytes.size()));
    return text;
}

/**
 * @brief Writes each kind of content block in the form of the protocol.
 */
struct ContentBlockWriter
{
    nlohmann::json operator()(const TextContent& text_content) const
    {
        nlohmann::json content_block = nlohmann::json::object();
        content_block["type"]        = "text";
        content_block["text"]        = text_content.text;
        return content_block;
    }

    nlohmann::json operator()(const ImageContent& image_content) const
    {
        nlohmann::json content_block = nlohmann::json::object();
        content_block["type"]        = "image";
        content_block["data"]        = encode_base64(image_content.bytes);
        content_block["mimeType"]    = image_content.mime_type;
        return content_block;
    }
};

} // namespace

nlohmann::json make_call_tool_result(const CallToolResult& call_tool_result)
{
    nlohmann::json content = nlohmann::json::array();
    for (const ContentBlock& content_block : call_tool_result.content) {
        content.push_back(std::visit(ContentBlockWriter{}, content_block));
    }

    nlohmann::json result = nlohmann::json::object();
    result["content"]     = std::move(content);
    result["isError"]     = call_tool_result.is_error;
    return result;
}

std::string make_notification(const std::string& method, nlohmann::json params)
{
    nlohmann::json message = nlohmann::json::object();
    message["jsonrpc"]     = "2.0";
    message["method"]      = method;
    message["params"]      = std::move(params);
    return serialize(message);
}

} // namespace Slic3r::Biz::Mcp::JsonRpc
