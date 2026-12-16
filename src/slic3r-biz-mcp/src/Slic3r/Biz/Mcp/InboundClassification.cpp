#include "InboundClassification.hpp"

#include <string>

#include <boost/beast/core/detail/base64.hpp>
#include <fmt/format.h>

#include "JsonRpc.hpp"
#include "TextUtils.hpp"

namespace Slic3r::Biz::Mcp {

namespace {

constexpr std::string_view protocol_version_meta_key = "io.modelcontextprotocol/protocolVersion";
constexpr std::string_view client_capabilities_meta_key =
    "io.modelcontextprotocol/clientCapabilities";

constexpr std::string_view base64_value_prefix = "=?base64?";
constexpr std::string_view base64_value_suffix = "?=";

/**
 * @brief Returns the value of a header without the spaces and tabs around it.
 */
std::optional<std::string_view> find_header_value(const std::optional<std::string>& header)
{
    if (!header.has_value()) {
        return std::nullopt;
    }

    std::string_view value = *header;
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) {
        value.remove_prefix(1);
    }

    while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) {
        value.remove_suffix(1);
    }

    return value;
}

/**
 * @brief Finds the metadata in the params of a request.
 *
 * @return Null when the params have no metadata object.
 */
const nlohmann::json* find_meta(const nlohmann::json& params)
{
    if (!params.is_object()) {
        return nullptr;
    }

    const nlohmann::json::const_iterator meta_iterator = params.find("_meta");
    if (meta_iterator == params.end() || !meta_iterator->is_object()) {
        return nullptr;
    }

    return &*meta_iterator;
}

/**
 * @brief Tells whether a request claims the modern era, which it does by the protocol version key.
 */
bool has_envelope_claim(const nlohmann::json* meta)
{
    return meta != nullptr && meta->find(protocol_version_meta_key) != meta->end();
}

/**
 * @brief Finds the first problem of the metadata of a request that claims the modern era.
 *
 * @return The key and what is wrong with it, or nothing for metadata without a problem.
 */
std::optional<std::string> find_envelope_error(const nlohmann::json& meta)
{
    const nlohmann::json::const_iterator version_iterator = meta.find(protocol_version_meta_key);
    const nlohmann::json::const_iterator capabilities_iterator =
        meta.find(client_capabilities_meta_key);
    // Missing keys come first, in the order of the specification.
    if (version_iterator == meta.end()) {
        return fmt::format("{}: missing", protocol_version_meta_key);
    }

    if (capabilities_iterator == meta.end()) {
        return fmt::format("{}: missing", client_capabilities_meta_key);
    }

    if (!version_iterator->is_string()) {
        return fmt::format("{}: expected a string", protocol_version_meta_key);
    }

    if (!capabilities_iterator->is_object()) {
        return fmt::format("{}: expected an object", client_capabilities_meta_key);
    }

    return std::nullopt;
}

/**
 * @brief Returns the protocol version that the metadata claims. It must have no problem.
 */
const std::string& claimed_protocol_version(const nlohmann::json& meta)
{
    return meta.find(protocol_version_meta_key)->get_ref<const std::string&>();
}

bool has_valid_modern_claim(const nlohmann::json* meta)
{
    return has_envelope_claim(meta)
        && !find_envelope_error(*meta).has_value()
        && is_modern_protocol_version(claimed_protocol_version(*meta));
}

/**
 * @brief Makes the refusal of a request of the modern era that the HTTP entry does not pass on.
 */
Response make_modern_error_response(
    const JsonRpcRequest& request,
    const JsonRpc::ErrorCode error_code,
    const std::string& message,
    const nlohmann::json& error_data = nullptr
)
{
    return JsonRpc::make_error_response(
        protocol_error_status(ProtocolEra::Modern, error_code),
        request.id,
        error_code,
        message,
        error_data
    );
}

Response make_header_mismatch_response(const JsonRpcRequest& request, const std::string& detail)
{
    return make_modern_error_response(
        request,
        JsonRpc::ErrorCode::HeaderMismatch,
        fmt::format("Bad Request: the request headers and body disagree: {}", detail)
    );
}

namespace base64 = boost::beast::detail::base64;

/**
 * @brief Decodes base64 text with padding.
 *
 * @return Nothing when the text is not in that form. Its length must be a multiple of four, it
 * may have only characters of the standard alphabet and no white space, and padding only at its
 * end. Bits after the last byte are ignored.
 */
std::optional<std::string> decode_base64(const std::string_view text)
{
    constexpr std::size_t characters_per_group = 4;
    if (text.size() % characters_per_group != 0) {
        return std::nullopt;
    }

    // Beast stops at the first padding or at a character outside the alphabet without an error.
    // So the text is valid only when nothing but its padding at the end was left unread.
    const std::size_t padding_count = text.ends_with("==") ? 2 : text.ends_with('=') ? 1 : 0;
    std::string bytes(base64::decoded_size(text.size()), '\0');
    const auto [byte_count, read_character_count] =
        base64::decode(bytes.data(), text.data(), text.size());
    if (read_character_count != text.size() - padding_count) {
        return std::nullopt;
    }

    bytes.resize(byte_count);
    return bytes;
}

/**
 * @brief Decodes a header value that the client may have sent as base64 between two markers.
 *
 * @return Nothing for a marked value that is not valid base64.
 */
std::optional<std::string> decode_header_value(const std::string_view value)
{
    const bool is_encoded = value.size() >= base64_value_prefix.size() + base64_value_suffix.size()
        && value.starts_with(base64_value_prefix)
        && value.ends_with(base64_value_suffix);
    if (!is_encoded) {
        return std::string(value);
    }

    return decode_base64(value.substr(
        base64_value_prefix.size(),
        value.size() - base64_value_prefix.size() - base64_value_suffix.size()
    ));
}

} // namespace

ResponseStatus protocol_error_status(const ProtocolEra era, const JsonRpc::ErrorCode error_code)
{
    switch (error_code) {
    case JsonRpc::ErrorCode::ParseError:
    case JsonRpc::ErrorCode::InvalidRequest:
    case JsonRpc::ErrorCode::HeaderMismatch:
    case JsonRpc::ErrorCode::UnsupportedProtocolVersion:
        return ResponseStatus::BadRequest;
    case JsonRpc::ErrorCode::MethodNotFound:
        return era == ProtocolEra::Modern ? ResponseStatus::NotFound : ResponseStatus::Ok;
    case JsonRpc::ErrorCode::InvalidParams:
        return era == ProtocolEra::Modern ? ResponseStatus::BadRequest : ResponseStatus::Ok;
    }

    return ResponseStatus::Ok;
}

nlohmann::json make_supported_modern_versions()
{
    nlohmann::json supported_versions = nlohmann::json::array();
    for (const std::string_view supported_version : modern_protocol_versions) {
        supported_versions.push_back(std::string(supported_version));
    }

    return supported_versions;
}

// The rule is the one of the reference implementation of the protocol.
// A request claims the modern era by the protocol version key in its metadata.
// 1. An initialize request without a valid claim is the legacy handshake.
// 2. A request with a claim is modern. Its metadata must be complete and its headers must agree.
// 3. A request without a claim that has a modern version header misses the metadata.
// 4. Any other request is legacy.
tl::expected<MessageClassification, Response>
classify_inbound_request(const JsonRpcRequest& request, const InboundHttpRequest& http_request)
{
    const std::optional<std::string_view> version_header =
        find_header_value(http_request.protocol_version_header);
    const bool is_version_header_modern =
        version_header.has_value() && is_modern_protocol_version(*version_header);
    const nlohmann::json* meta = find_meta(request.params);

    if (request.method == "initialize" && !has_valid_modern_claim(meta)) {
        if (is_version_header_modern) {
            return tl::unexpected(make_header_mismatch_response(
                request,
                "an initialize request (legacy handshake) was sent with a modern "
                "MCP-Protocol-Version header"
            ));
        }

        return MessageClassification{.era = ProtocolEra::Legacy, .revision = {}};
    }

    if (has_envelope_claim(meta)) {
        if (const std::optional<std::string> envelope_error = find_envelope_error(*meta)) {
            return tl::unexpected(make_modern_error_response(
                request,
                JsonRpc::ErrorCode::InvalidParams,
                fmt::format(
                    "Invalid _meta envelope for protocol revision {}: {}",
                    modern_protocol_versions.front(),
                    *envelope_error
                )
            ));
        }

        const std::string& claimed_version = claimed_protocol_version(*meta);
        // The reference implementation joins the values of a repeated header, which then never
        // match the body. A repeated header is refused here in the same place.
        if (http_request.is_protocol_version_header_repeated) {
            return tl::unexpected(make_header_mismatch_response(
                request,
                "the MCP-Protocol-Version header is sent more than once"
            ));
        }

        if (version_header.has_value() && *version_header != claimed_version) {
            return tl::unexpected(make_header_mismatch_response(
                request,
                fmt::format(
                    "the body envelope names protocol version {} but the MCP-Protocol-Version "
                    "header names {}",
                    shorten_echoed_text(claimed_version),
                    shorten_echoed_text(*version_header)
                )
            ));
        }

        if (http_request.is_mcp_method_header_repeated) {
            return tl::unexpected(make_header_mismatch_response(
                request,
                "the Mcp-Method header is sent more than once"
            ));
        }

        const std::optional<std::string_view> method_header =
            find_header_value(http_request.mcp_method_header);
        if (method_header.has_value() && *method_header != request.method) {
            return tl::unexpected(make_header_mismatch_response(
                request,
                fmt::format(
                    "the body names method {} but the Mcp-Method header names {}",
                    shorten_echoed_text(request.method),
                    shorten_echoed_text(*method_header)
                )
            ));
        }

        return MessageClassification{.era = ProtocolEra::Modern, .revision = claimed_version};
    }

    if (is_version_header_modern) {
        std::string missing_keys = "_meta";
        if (meta != nullptr) {
            missing_keys = std::string(protocol_version_meta_key);
            if (meta->find(client_capabilities_meta_key) == meta->end()) {
                missing_keys += fmt::format(", {}", client_capabilities_meta_key);
            }
        }

        return tl::unexpected(make_modern_error_response(
            request,
            JsonRpc::ErrorCode::InvalidParams,
            fmt::format(
                "Invalid params: the MCP-Protocol-Version header names protocol revision {}, but "
                "the request is missing the required per-request envelope key(s): {}",
                shorten_echoed_text(*version_header),
                missing_keys
            )
        ));
    }

    return MessageClassification{.era = ProtocolEra::Legacy, .revision = {}};
}

std::optional<Response> find_standard_header_error(
    const JsonRpcRequest& request,
    const InboundHttpRequest& http_request,
    const MessageClassification& classification
)
{
    if (!http_request.protocol_version_header.has_value()) {
        return make_header_mismatch_response(
            request,
            fmt::format(
                "the body envelope names protocol version {} but the required "
                "MCP-Protocol-Version header is absent",
                shorten_echoed_text(classification.revision)
            )
        );
    }

    if (!http_request.mcp_method_header.has_value()) {
        return make_header_mismatch_response(
            request,
            fmt::format(
                "the body names method {} but the required Mcp-Method header is absent",
                shorten_echoed_text(request.method)
            )
        );
    }

    if (request.method != "tools/call") {
        return std::nullopt;
    }

    // A body without the tool name is answered later by the server.
    const std::optional<std::string> tool_name = JsonRpc::find_string(request.params, "name");
    if (!tool_name.has_value()) {
        return std::nullopt;
    }

    const std::optional<std::string_view> name_header =
        find_header_value(http_request.mcp_name_header);
    if (!name_header.has_value()) {
        return make_header_mismatch_response(
            request,
            fmt::format(
                "the body carries params.name=\"{}\" but the required Mcp-Name header is absent",
                shorten_echoed_text(*tool_name)
            )
        );
    }

    if (http_request.is_mcp_name_header_repeated) {
        return make_header_mismatch_response(request, "the Mcp-Name header is sent more than once");
    }

    const std::optional<std::string> decoded_name = decode_header_value(*name_header);
    if (!decoded_name.has_value()) {
        return make_header_mismatch_response(
            request,
            "the Mcp-Name header carries an invalid Base64 sentinel value"
        );
    }

    if (*decoded_name != *tool_name) {
        return make_header_mismatch_response(
            request,
            fmt::format(
                "the body carries params.name=\"{}\" but the Mcp-Name header names \"{}\"",
                shorten_echoed_text(*tool_name),
                shorten_echoed_text(*decoded_name)
            )
        );
    }

    return std::nullopt;
}

Response make_unsupported_protocol_version_response(
    const JsonRpcRequest& request,
    const std::string_view requested_version
)
{
    nlohmann::json error_data = nlohmann::json::object();
    error_data["supported"]   = make_supported_modern_versions();
    error_data["requested"]   = shorten_echoed_text(requested_version);
    return make_modern_error_response(
        request,
        JsonRpc::ErrorCode::UnsupportedProtocolVersion,
        fmt::format("Unsupported protocol version: {}", shorten_echoed_text(requested_version)),
        error_data
    );
}

Response make_invalid_message_response(const JsonRpc::InvalidMessage& invalid_message)
{
    // A modern request gets the id that it was sent with whenever it can be read, as the base
    // protocol asks. The legacy era keeps the id null that its clients always got.
    const bool is_modern_request = has_envelope_claim(find_meta(invalid_message.params));
    return JsonRpc::make_error_response(
        protocol_error_status(
            is_modern_request ? ProtocolEra::Modern : ProtocolEra::Legacy,
            invalid_message.error_code
        ),
        is_modern_request ? invalid_message.readable_request_id : nlohmann::json(nullptr),
        invalid_message.error_code,
        invalid_message.error_message
    );
}

bool is_protocol_version_header_refused(const std::optional<std::string>& protocol_version_header)
{
    if (!protocol_version_header.has_value() || protocol_version_header->empty()) {
        return false;
    }

    const bool is_served = is_legacy_protocol_version_supported(*protocol_version_header)
        || is_modern_protocol_version(*protocol_version_header);
    return !is_served;
}

Response make_refused_protocol_version_header_response()
{
    // Not an error of the protocol with a code, so it does not go through the table above.
    return Response{
        .status       = ResponseStatus::BadRequest,
        .body         = "Unsupported protocol version.",
        .content_type = ResponseContentType::PlainText,
    };
}

} // namespace Slic3r::Biz::Mcp
