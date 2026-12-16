#include <catch2/catch_test_macros.hpp>

#include <string>

#include "Slic3r/App/Mcp/McpServerKeyStore.hpp"
#include "Slic3r/TestUtils/MemorySecretStore.hpp"

using Slic3r::App::Mcp::McpServerKeyStore;

namespace {

/**
 * @brief Returns the key that the secret store holds for the MCP server.
 */
std::string read_stored_key(const Tests::MemorySecretStore& secret_store)
{
    return secret_store.secrets.at(std::string(McpServerKeyStore::secret_store_service)).second;
}

} // namespace

TEST_CASE("MCP server key store generates the key once and loads it later", "[Mcp]")
{
    Tests::MemorySecretStore secret_store;
    McpServerKeyStore key_store{secret_store};
    REQUIRE(key_store.load_or_create());
    CHECK(key_store.is_available());
    CHECK(read_stored_key(secret_store) == key_store.key());

    McpServerKeyStore key_store_of_next_start{secret_store};
    REQUIRE(key_store_of_next_start.load_or_create());
    CHECK(key_store_of_next_start.key() == key_store.key());
}

TEST_CASE(
    "MCP server key store keeps the loaded key while the secret store can not be read",
    "[Mcp]"
)
{
    Tests::MemorySecretStore secret_store;
    McpServerKeyStore key_store{secret_store};
    REQUIRE(key_store.load_or_create());
    const std::string loaded_key = key_store.key();

    secret_store.fail_loading = true;
    CHECK(key_store.load_or_create());
    CHECK(key_store.key() == loaded_key);
    CHECK(read_stored_key(secret_store) == loaded_key);
}
