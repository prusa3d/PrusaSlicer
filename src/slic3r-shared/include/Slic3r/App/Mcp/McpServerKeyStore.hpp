#pragma once

#include <string>
#include <string_view>

namespace Slic3r::Biz::Platform {
class ISecretStore;
} // namespace Slic3r::Biz::Platform

namespace Slic3r::App::Mcp {

/**
 * @brief Keeps the API key of the MCP server in the secret store of the system and nowhere else.
 */
class McpServerKeyStore
{
public:
    /// The name of the record of the key in the secret store.
    static constexpr std::string_view secret_store_service = "PrusaSlicerMcpServer";

    explicit McpServerKeyStore(Biz::Platform::ISecretStore& secret_store);

    /**
     * @brief Loads the key from the secret store. When there is none, a key loaded before stays,
     * or a new key is generated and saved there.
     *
     * @return False when no key is available, because the store could neither load nor save it.
     */
    bool load_or_create();

    /**
     * @brief Generates a new key and saves it. The old key stays when the new one can not be saved.
     *
     * @return False when the new key could not be saved.
     */
    bool regenerate();

    /**
     * @brief Tells whether the key was loaded or saved.
     */
    bool is_available() const;

    /**
     * @brief Returns the key, or an empty text while it is not available.
     */
    const std::string& key() const;

private:
    Biz::Platform::ISecretStore& m_secret_store;
    /// Empty while no key is available.
    std::string m_key;
};

} // namespace Slic3r::App::Mcp
