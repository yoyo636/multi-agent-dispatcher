cmake_minimum_required(VERSION 3.16)
project(multi_agent_dispatcher
    VERSION 1.0.0
    DESCRIPTION "Cross-agent task dispatcher for Hermes / Kimi WebBridge / Ollama / Claude Code"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(BUILD_TESTS "Build unit tests" ON)
option(BUILD_EXAMPLES "Build example binary" ON)

find_package(Threads REQUIRED)
find_package(CURL REQUIRED)

# ---------------------------------------------------------------------------
# nlohmann/json (header-only) via FetchContent
# ---------------------------------------------------------------------------
include(FetchContent)
FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(nlohmann_json)

# ---------------------------------------------------------------------------
# Sources — listed explicitly so CMake picks up new files via re-configure
# (NOT GLOB_RECURSE, which silently misses files added between builds)
# ---------------------------------------------------------------------------
set(MAD_SOURCES
    src/registry.cpp
    src/http_client.cpp
    src/dispatcher.cpp
    src/logger.cpp
    src/mock_http_server.cpp
)

set(MAD_HEADERS
    include/agent.h
    include/registry.h
    include/dispatcher.h
    include/http_client.h
    include/logger.h
    include/mock_http_server.h
    src/json_util.h
)

add_library(multi_agent_dispatcher STATIC ${MAD_SOURCES} ${MAD_HEADERS})
target_include_directories(multi_agent_dispatcher
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(multi_agent_dispatcher
    PUBLIC nlohmann_json::nlohmann_json
    PRIVATE Threads::Threads CURL::libcurl)

target_compile_options(multi_agent_dispatcher PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall -Wextra -Wpedantic -Werror>
)

# ---------------------------------------------------------------------------
# Example binary
# ---------------------------------------------------------------------------
if(BUILD_EXAMPLES)
    add_executable(dispatcher_example src/main.cpp)
    target_link_libraries(dispatcher_example PRIVATE multi_agent_dispatcher)
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(BUILD_TESTS)
    include(FetchContent)
    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.14.0
        GIT_SHALLOW TRUE
    )
    # Prevent GoogleTest from overriding compiler/linker options
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    enable_testing()

    add_executable(dispatcher_test
        tests/test_dispatcher.cpp
        tests/test_registry.cpp
        tests/test_http_client.cpp
    )
    target_include_directories(dispatcher_test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(dispatcher_test
        PRIVATE multi_agent_dispatcher gtest gtest_main)
    add_test(NAME dispatcher_test COMMAND dispatcher_test)
endif()

# ---------------------------------------------------------------------------
# Install
# ---------------------------------------------------------------------------
include(GNUInstallDirs)
install(TARGETS multi_agent_dispatcher
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY config/ DESTINATION ${CMAKE_INSTALL_DATADIR}/multi-agent-dispatcher)