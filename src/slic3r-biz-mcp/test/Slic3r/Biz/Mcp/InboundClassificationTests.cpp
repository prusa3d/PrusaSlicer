#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "Slic3r/Biz/Mcp/InboundClassification.hpp"

using namespace Slic3r::Biz::Mcp;

namespace {

JsonRpcRequest make_request(std::string method, nlohmann::json params)
{
    return JsonRpcRequest{.id = 7, .method = std::move(method), .params = std::move(params)};
}

nlohmann::json make_modern_meta(const std::string& protocol_version = "2026-07-28")
{
    return nlohmann::json{
        {"io.modelcontextprotocol/protocolVersion", protocol_version},
        {"io.modelcontextprotocol/clientCapabilities", nlohmann::json::object()},
    };
}

InboundHttpRequest make_modern_headers(
    std::string method,
    std::optional<std::string> tool_name = std::nullopt,
    std::string protocol_version         = "2026-07-28"
)
{
    return InboundHttpRequest{
        .protocol_version_header = std::move(protocol_version),
        .mcp_method_header       = std::move(method),
        .mcp_name_header         = std::move(tool_name),
    };
}

MessageClassification
classify_accepted(const JsonRpcRequest& request, const InboundHttpRequest& http_request)
{
    const tl::expected<MessageClassification, Response> classification =
        classify_inbound_request(request, http_request);
    REQUIRE(classification.has_value());
    return *classification;
}

/**
 * @brief Classifies a request that must be refused and returns the code of the error.
 */
int classify_refused(const JsonRpcRequest& request, const InboundHttpRequest& http_request)
{
    const tl::expected<MessageClassification, Response> classification =
        classify_inbound_request(request, http_request);
    REQUIRE_FALSE(classification.has_value());
    CHECK(classification.error().status == ResponseStatus::BadRequest);
    const nlohmann::json body = nlohmann::json::parse(classification.error().body);
    CHECK(body["id"] == 7);
    return body["error"]["code"].get<int>();
}

// The classification of every request whose standard headers the tests check.
const MessageClassification modern_classification{
    .era      = ProtocolEra::Modern,
    .revision = "2026-07-28",
};

/**
 * @brief Checks the standard headers of a request that must be refused and returns the error code.
 */
int find_refused_header(const JsonRpcRequest& request, const InboundHttpRequest& http_request)
{
    const std::optional<Response> error =
        find_standard_header_error(request, http_request, modern_classification);
    REQUIRE(error.has_value());
    CHECK(error->status == ResponseStatus::BadRequest);
    const nlohmann::json body = nlohmann::json::parse(error->body);
    CHECK(body["id"] == 7);
    return body["error"]["code"].get<int>();
}

bool
has_standard_header_error(const JsonRpcRequest& request, const InboundHttpRequest& http_request)
{
    return find_standard_header_error(request, http_request, modern_classification).has_value();
}

} // namespace

TEST_CASE("MCP classifies a request without a claim of the modern era as legacy", "[Mcp]")
{
    for (const nlohmann::json& params :
         {nlohmann::json::object(),
          nlohmann::json{{"_meta", {{"progressToken", "token"}}}},
          nlohmann::json{
              {"_meta",
               {{"io.modelcontextprotocol/clientInfo", {{"name", "client"}}},
                {"io.modelcontextprotocol/clientCapabilities", nlohmann::json::object()}}}
          },
          nlohmann::json{{"_meta", "not an object"}},
          nlohmann::json::array({1})})
    {
        CAPTURE(params);
        CHECK(
            classify_accepted(make_request("tools/list", params), InboundHttpRequest{}).era
            == ProtocolEra::Legacy
        );
    }

    SECTION("also with a version header of the legacy era")
    {
        CHECK(
            classify_accepted(
                make_request("tools/list", nlohmann::json::object()),
                InboundHttpRequest{.protocol_version_header = "2025-11-25"}
            )
                .era
            == ProtocolEra::Legacy
        );
    }
}

TEST_CASE("MCP classifies a request with a claim as modern, also without headers", "[Mcp]")
{
    const MessageClassification with_headers = classify_accepted(
        make_request("tools/list", {{"_meta", make_modern_meta()}}),
        make_modern_headers("tools/list")
    );
    CHECK(with_headers.era == ProtocolEra::Modern);
    CHECK(with_headers.revision == "2026-07-28");

    CHECK(
        classify_accepted(
            make_request("tools/list", {{"_meta", make_modern_meta()}}),
            InboundHttpRequest{}
        )
            .era
        == ProtocolEra::Modern
    );

    SECTION("a claim of a revision of another era or of no known era is modern too")
    {
        for (const std::string revision : {"2025-11-25", "v999.0.0"}) {
            const MessageClassification classification = classify_accepted(
                make_request("tools/list", {{"_meta", make_modern_meta(revision)}}),
                InboundHttpRequest{}
            );
            CHECK(classification.era == ProtocolEra::Modern);
            CHECK(classification.revision == revision);
        }
    }
}

TEST_CASE("MCP classifies initialize as legacy unless it carries a valid modern claim", "[Mcp]")
{
    CHECK(
        classify_accepted(
            make_request("initialize", {{"protocolVersion", "2025-11-25"}}),
            InboundHttpRequest{}
        )
            .era
        == ProtocolEra::Legacy
    );
    CHECK(
        classify_accepted(
            make_request("initialize", {{"_meta", make_modern_meta()}}),
            make_modern_headers("initialize")
        )
            .era
        == ProtocolEra::Modern
    );

    SECTION("an incomplete claim leaves it legacy")
    {
        CHECK(
            classify_accepted(
                make_request(
                    "initialize",
                    {{"_meta", {{"io.modelcontextprotocol/protocolVersion", "2026-07-28"}}}}
                ),
                InboundHttpRequest{}
            )
                .era
            == ProtocolEra::Legacy
        );
    }
}

TEST_CASE("MCP refuses a claim of the modern era with incomplete metadata", "[Mcp]")
{
    CHECK(
        classify_refused(
            make_request(
                "tools/list",
                {{"_meta",
                  {{"io.modelcontextprotocol/protocolVersion", 5},
                   {"io.modelcontextprotocol/clientCapabilities", nlohmann::json::object()}}}}
            ),
            InboundHttpRequest{}
        )
        == -32602
    );
    CHECK(
        classify_refused(
            make_request(
                "tools/list",
                {{"_meta",
                  {{"io.modelcontextprotocol/protocolVersion", "2026-07-28"},
                   {"io.modelcontextprotocol/clientCapabilities", "all"}}}}
            ),
            InboundHttpRequest{}
        )
        == -32602
    );
}

TEST_CASE("MCP refuses headers that disagree with the claim in the body", "[Mcp]")
{
    const JsonRpcRequest request = make_request("tools/list", {{"_meta", make_modern_meta()}});

    CHECK(classify_refused(request, make_modern_headers("TOOLS/LIST")) == -32020);

    SECTION("spaces and tabs around the values do not matter")
    {
        CHECK(
            classify_accepted(request, make_modern_headers(" tools/list\t", {}, "\t2026-07-28 "))
                .era
            == ProtocolEra::Modern
        );
    }
}

TEST_CASE("MCP requires the standard headers on a request of the modern era", "[Mcp]")
{
    const JsonRpcRequest call_request =
        make_request("tools/call", {{"name", "echo"}, {"_meta", make_modern_meta()}});

    SECTION("the tool name may come as base64 between markers")
    {
        CHECK_FALSE(has_standard_header_error(
            call_request,
            make_modern_headers("tools/call", "=?base64?ZWNobw==?=")
        ));
        CHECK(
            find_refused_header(
                call_request,
                make_modern_headers("tools/call", "=?base64?ZWNobw?=")
            )
            == -32020
        );
    }

    SECTION("spaces around the tool name do not matter")
    {
        CHECK_FALSE(
            has_standard_header_error(call_request, make_modern_headers("tools/call", " echo "))
        );
    }
}
