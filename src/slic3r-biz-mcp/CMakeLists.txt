project(slic3r-biz-mcp)

add_library(slic3r-biz-mcp STATIC
        include/Slic3r/Biz/Mcp/ToolParameter.hpp
        src/Slic3r/Biz/Mcp/ToolParameter.cpp
        include/Slic3r/Biz/Mcp/Tool.hpp
        src/Slic3r/Biz/Mcp/Tool.cpp
        include/Slic3r/Biz/Mcp/IToolGroup.hpp
        include/Slic3r/Biz/Mcp/ToolRegistry.hpp
        src/Slic3r/Biz/Mcp/ToolRegistry.cpp
        include/Slic3r/Biz/Mcp/ToolOperation.hpp
        src/Slic3r/Biz/Mcp/ToolOperation.cpp
        include/Slic3r/Biz/Mcp/ToolOperationRegistry.hpp
        src/Slic3r/Biz/Mcp/ToolOperationRegistry.cpp
        include/Slic3r/Biz/Mcp/IToolExecutor.hpp
        include/Slic3r/Biz/Mcp/IResponseSink.hpp
        include/Slic3r/Biz/Mcp/TransportContext.hpp
        include/Slic3r/Biz/Mcp/PendingRequest.hpp
        src/Slic3r/Biz/Mcp/PendingRequest.cpp
        src/Slic3r/Biz/Mcp/TextUtils.hpp
        src/Slic3r/Biz/Mcp/TextUtils.cpp
        include/Slic3r/Biz/Mcp/JsonRpcMessage.hpp
        src/Slic3r/Biz/Mcp/JsonRpc.hpp
        src/Slic3r/Biz/Mcp/JsonRpc.cpp
        include/Slic3r/Biz/Mcp/ProtocolVersion.hpp
        src/Slic3r/Biz/Mcp/ProtocolVersion.cpp
        include/Slic3r/Biz/Mcp/ServerInfo.hpp
        include/Slic3r/Biz/Mcp/Server.hpp
        src/Slic3r/Biz/Mcp/Server.cpp
        src/Slic3r/Biz/Mcp/InboundHttpRequest.hpp
        src/Slic3r/Biz/Mcp/InboundClassification.hpp
        src/Slic3r/Biz/Mcp/InboundClassification.cpp
        src/Slic3r/Biz/Mcp/ResultEncoder.hpp
        src/Slic3r/Biz/Mcp/ResultEncoder.cpp
        src/Slic3r/Biz/Mcp/HttpEntry.hpp
        src/Slic3r/Biz/Mcp/HttpEntry.cpp
        src/Slic3r/Biz/Mcp/HttpRequestValidation.hpp
        src/Slic3r/Biz/Mcp/HttpRequestValidation.cpp
        src/Slic3r/Biz/Mcp/HttpConnection.hpp
        src/Slic3r/Biz/Mcp/HttpConnection.cpp
        include/Slic3r/Biz/Mcp/IStreamableHttpTransportListener.hpp
        include/Slic3r/Biz/Mcp/StreamableHttpTransport.hpp
        src/Slic3r/Biz/Mcp/StreamableHttpTransport.cpp
)
target_include_directories(slic3r-biz-mcp PUBLIC include)
target_include_directories(slic3r-biz-mcp PRIVATE src)

find_package(nlohmann_json 3.11 REQUIRED)

target_link_libraries(slic3r-biz-mcp PUBLIC
    slic3r-base
    nlohmann_json::nlohmann_json
)
target_link_libraries(slic3r-biz-mcp PRIVATE
    slic3r-jthread
)

if(SLIC3R_BUILD_TESTS)
    add_executable(slic3r-biz-mcp-tests
        test/Slic3r/Biz/Mcp/TestTools.hpp
        test/Slic3r/Biz/Mcp/ToolParameterTests.cpp
        test/Slic3r/Biz/Mcp/ToolOperationTests.cpp
        test/Slic3r/Biz/Mcp/HttpEntryTests.cpp
        test/Slic3r/Biz/Mcp/InboundClassificationTests.cpp
        test/Slic3r/Biz/Mcp/StreamableHttpTransportTests.cpp
        test/Slic3r/Biz/Mcp/LegacyWireTests.cpp
        test/Slic3r/Biz/Mcp/ModernWireTests.cpp
    )
    target_include_directories(slic3r-biz-mcp-tests PRIVATE test src)

    target_link_libraries(slic3r-biz-mcp-tests PRIVATE slic3r-biz-mcp Catch2::Catch2WithMain)

    add_test(NAME slic3r-biz-mcp-tests
        COMMAND slic3r-biz-mcp-tests ${CATCH_ALL_ARGS}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )
endif()
