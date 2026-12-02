#pragma once

#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include <boost/beast/http.hpp>

namespace Slic3r::Biz::Mcp {

using HttpRequest  = boost::beast::http::request<boost::beast::http::string_body>;
using HttpResponse = boost::beast::http::response<boost::beast::http::string_body>;

constexpr std::string_view endpoint_path = "/mcp";

/**
 * @brief Holds the API key that every request must carry. Any thread may read or change it.
 */
class RequiredKey
{
public:
    /**
     * @brief Returns a copy of the key, so that a later change does not touch it.
     */
    std::optional<std::string> get() const;
    void set(std::optional<std::string> key);

private:
    mutable std::mutex m_mutex;
    /// Nothing when the requests need no key.
    std::optional<std::string> m_key;
};

HttpResponse make_http_response(
    const HttpRequest& request,
    boost::beast::http::status status,
    std::string body              = {},
    std::string_view content_type = "text/plain"
);

/**
 * @brief Checks whether the request may be passed on. It does not look into the body.
 *
 * @param required_key The API key that the request must carry as a Bearer token in the
 * Authorization header, or none. An empty key matches no request.
 * @return The response for a request that must be refused.
 */
std::optional<HttpResponse> find_http_request_error(
    const HttpRequest& request,
    const std::optional<std::string>& required_key
);

} // namespace Slic3r::Biz::Mcp
