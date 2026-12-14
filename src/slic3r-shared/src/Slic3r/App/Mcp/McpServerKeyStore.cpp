#include "Slic3r/App/Mcp/McpServerKeyStore.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <utility>

#include <boost/beast/core/detail/base64.hpp>
#include <openssl/rand.h>

#include "Slic3r/Biz/Platform/ISecretStore.hpp"
#include "Slic3r/Log.hpp"

namespace Slic3r::App::Mcp {

namespace {

namespace base64 = boost::beast::detail::base64;

/// The secret store keeps a user name with every secret. It only names what the record holds.
constexpr std::string_view secret_store_user = "api_key";

/// 256 random bits, so that nobody can guess the key.
constexpr std::size_t key_byte_count = 32;

/**
 * @brief Generates a key from the cryptographic random source of OpenSSL.
 *
 * @return Nothing when the random source fails.
 */
std::optional<std::string> generate_key()
{
    std::array<unsigned char, key_byte_count> key_bytes{};
    if (RAND_bytes(key_bytes.data(), static_cast<int>(key_bytes.size())) != 1) {
        return std::nullopt;
    }

    // The bytes are written as base64url without padding.
    std::string key(base64::encoded_size(key_bytes.size()), '\0');
    key.resize(base64::encode(key.data(), key_bytes.data(), key_bytes.size()));
    std::replace(key.begin(), key.end(), '+', '-');
    std::replace(key.begin(), key.end(), '/', '_');
    key.erase(key.find_last_not_of('=') + 1);
    return key;
}

} // namespace

McpServerKeyStore::McpServerKeyStore(Biz::Platform::ISecretStore& secret_store) :
    m_secret_store(secret_store)
{}

bool McpServerKeyStore::load_or_create()
{
    std::string user;
    std::string stored_key;
    if (m_secret_store.load_secret(std::string(secret_store_service), user, stored_key)
        && !stored_key.empty())
    {
        m_key = std::move(stored_key);
        return true;
    }

    // A new key would disconnect the AI agents that use the known one.
    if (!m_key.empty()) {
        SPDLOG_WARN("MCP server keeps its API key, because the stored key could not be loaded.");
        return true;
    }

    // The store does not tell a missing key from a failure, so both lead to a new key.
    SPDLOG_INFO("No API key of the MCP server could be loaded, so a new one is generated.");
    return regenerate();
}

bool McpServerKeyStore::regenerate()
{
    std::optional<std::string> new_key = generate_key();
    if (!new_key.has_value()) {
        SPDLOG_ERROR("The random source failed to generate an API key of the MCP server.");
        return false;
    }

    if (!m_secret_store.save_secret(
            std::string(secret_store_service),
            std::string(secret_store_user),
            *new_key
        ))
    {
        SPDLOG_ERROR("The new API key of the MCP server could not be saved to the secret store.");
        return false;
    }

    m_key = std::move(*new_key);
    return true;
}

bool McpServerKeyStore::is_available() const
{
    return !m_key.empty();
}

const std::string& McpServerKeyStore::key() const
{
    return m_key;
}

} // namespace Slic3r::App::Mcp
