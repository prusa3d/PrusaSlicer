#include "HttpRequestValidation.hpp"

#include <utility>

#include <boost/algorithm/string/predicate.hpp>

namespace Slic3r::Biz::Mcp {

namespace http = boost::beast::http;

namespace {

/**
 * @brief Tells whether a Host header names this computer. Other names mean a DNS rebinding attack.
 */
bool is_loopback_host(const std::string_view host)
{
    if (host.starts_with('[')) {
        return host == "[::1]" || host.starts_with("[::1]:");
    }

    const std::string_view host_name = host.substr(0, host.find(':'));
    return host_name == "localhost" || host_name == "127.0.0.1";
}

/**
 * @brief Tells whether the origin belongs to a web page served by this computer.
 */
bool is_loopback_origin(const std::string_view origin)
{
    for (const std::string_view scheme :
         {std::string_view{"http://"}, std::string_view{"https://"}})
    {
        if (origin.starts_with(scheme)) {
            return is_loopback_host(origin.substr(scheme.size()));
        }
    }

    return false;
}

constexpr std::string_view bearer_scheme = "Bearer";

/**
 * @brief Returns the token of Bearer credentials, or nothing when there are no Bearer credentials.
 */
std::optional<std::string_view> find_bearer_token(const std::string_view credentials)
{
    // The scheme is case insensitive and one or more spaces separate it from the token.
    const std::size_t scheme_end = credentials.find(' ');
    if (scheme_end == std::string_view::npos
        || !boost::algorithm::iequals(credentials.substr(0, scheme_end), bearer_scheme))
    {
        return std::nullopt;
    }

    const std::size_t token_start = credentials.find_first_not_of(' ', scheme_end);
    if (token_start == std::string_view::npos) {
        return std::string_view{};
    }

    return credentials.substr(token_start);
}

/**
 * @brief Compares a token with the key in a time that depends only on the length of the key, so
 * that the time of an answer does not tell how much of a guessed token was right.
 */
bool is_token_equal_to_key(const std::string_view token, const std::string_view key)
{
    unsigned char difference = static_cast<unsigned char>(token.size() != key.size());
    for (std::size_t index = 0; index < key.size(); ++index) {
        const char token_character = index < token.size() ? token[index] : '\0';
        difference |= static_cast<unsigned char>(token_character ^ key[index]);
    }

    return difference == 0;
}

/**
 * @brief Makes the response for a request that does not carry the required key, with the error
 * codes of RFC 6750.
 */
std::optional<HttpResponse> find_authorization_error(
    const HttpRequest& request,
    const std::optional<std::string>& required_key
)
{
    if (!required_key.has_value()) {
        return std::nullopt;
    }

    const std::optional<std::string_view> token =
        find_bearer_token(request[http::field::authorization]);
    if (!token.has_value()) {
        // A client that sent no token gets no error code, only the scheme to use.
        HttpResponse response = make_http_response(
            request,
            http::status::unauthorized,
            "Send the API key as a Bearer token in the Authorization header."
        );
        response.set(http::field::www_authenticate, bearer_scheme);
        return response;
    }

    // An empty key must not match an empty token.
    if (required_key->empty() || !is_token_equal_to_key(*token, *required_key)) {
        HttpResponse response =
            make_http_response(request, http::status::unauthorized, "Invalid API key.");
        response.set(http::field::www_authenticate, "Bearer error=\"invalid_token\"");
        return response;
    }

    return std::nullopt;
}

} // namespace

std::optional<std::string> RequiredKey::get() const
{
    const std::lock_guard<std::mutex> lock(m_mutex);
    return m_key;
}

void RequiredKey::set(std::optional<std::string> key)
{
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_key = std::move(key);
}

HttpResponse make_http_response(
    const HttpRequest& request,
    const http::status status,
    std::string body,
    const std::string_view content_type
)
{
    HttpResponse response{status, request.version()};
    response.keep_alive(request.keep_alive());
    if (!body.empty()) {
        response.set(http::field::content_type, content_type);
        response.body() = std::move(body);
    }

    response.prepare_payload();
    return response;
}

std::optional<HttpResponse> find_http_request_error(
    const HttpRequest& request,
    const std::optional<std::string>& required_key
)
{
    if (!is_loopback_host(request[http::field::host])) {
        return make_http_response(request, http::status::forbidden, "Invalid Host header.");
    }

    const std::string_view origin = request[http::field::origin];
    if (!origin.empty() && !is_loopback_origin(origin)) {
        return make_http_response(request, http::status::forbidden, "Invalid Origin header.");
    }

    if (std::optional<HttpResponse> authorization_error =
            find_authorization_error(request, required_key))
    {
        return authorization_error;
    }

    const std::string_view target = request.target();
    if (target.substr(0, target.find('?')) != endpoint_path) {
        return make_http_response(request, http::status::not_found, "Use the /mcp endpoint.");
    }

    if (request.method() != http::verb::post) {
        // The server sends no messages on its own and has no sessions, so only POST makes sense.
        HttpResponse response = make_http_response(request, http::status::method_not_allowed);
        response.set(http::field::allow, "POST");
        return response;
    }

    if (!boost::algorithm::istarts_with(request[http::field::content_type], "application/json")) {
        return make_http_response(
            request,
            http::status::unsupported_media_type,
            "Use the application/json content type."
        );
    }

    // The protocol version header is checked by the HTTP entry, because only the body tells
    // whether the request is one of the modern era.
    return std::nullopt;
}

} // namespace Slic3r::Biz::Mcp
