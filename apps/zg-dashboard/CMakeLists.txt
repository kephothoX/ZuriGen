# ---------------------------------------------------------------------------
# zg-dashboard -- local web UI (127.0.0.1 only) for scenarios, the decision
# inspector, event timeline, replay and report export.
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.25)

set(ZG_WEB_DIR   "${CMAKE_CURRENT_SOURCE_DIR}/web")
set(ZG_WEB_FILES "${ZG_WEB_DIR}/index.html" "${ZG_WEB_DIR}/style.css"
                 "${ZG_WEB_DIR}/view.js"    "${ZG_WEB_DIR}/app.js")
set(ZG_ASSETS_CPP "${CMAKE_CURRENT_BINARY_DIR}/assets.cpp")

# Re-embed the web files whenever one of them changes.
add_custom_command(
    OUTPUT  "${ZG_ASSETS_CPP}"
    COMMAND "${CMAKE_COMMAND}" -DWEB_DIR=${ZG_WEB_DIR} -DOUTPUT=${ZG_ASSETS_CPP}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_assets.cmake"
    DEPENDS ${ZG_WEB_FILES} "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_assets.cmake"
    COMMENT "Embedding dashboard web assets"
    VERBATIM)

# Everything except main(): shared by the executable and the unit tests.
add_library(zg-dashboard-core STATIC
    src/dashboard_app.cpp
    src/http.cpp
    "${ZG_ASSETS_CPP}"
)
target_include_directories(zg-dashboard-core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
find_package(Threads REQUIRED)
target_link_libraries(zg-dashboard-core PUBLIC zg-simulator zg-evidence zg-reporting Threads::Threads)
if(WIN32)
    target_link_libraries(zg-dashboard-core PUBLIC ws2_32)
endif()

add_executable(zg-dashboard src/main.cpp)
target_link_libraries(zg-dashboard PRIVATE zg-dashboard-core)
# Default location of the generated codelab pages (override with --codelabs-dir).
target_compile_definitions(zg-dashboard PRIVATE ZG_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
find_package(Threads REQUIRED)
target_link_libraries(zg-dashboard PRIVATE Threads::Threads)

if(ZURIGENMEDASSIST_BUILD_TESTS)
    include(GoogleTest)
    add_executable(zg-dashboard-tests tests/test_dashboard_app.cpp)
    target_link_libraries(zg-dashboard-tests PRIVATE zg-dashboard-core zg-drive-core GTest::gtest_main)
    gtest_discover_tests(zg-dashboard-tests)

    # Real sockets, security checks included.
    add_test(NAME dashboard.http_self_test COMMAND zg-dashboard --self-test)

    # UI rendering logic (view.js) against state produced by the real server code.
    find_program(ZG_NODE node)
    if(ZG_NODE)
        set(_fixture "${CMAKE_CURRENT_BINARY_DIR}/ui-fixture.json")
        add_test(NAME dashboard.ui_fixture
                 COMMAND zg-dashboard --write-state ${_fixture} --scenario person-in-path --steps 20)
        set_tests_properties(dashboard.ui_fixture PROPERTIES FIXTURES_SETUP zg_ui_fixture)
        # The same, for a session with two robots (one held by a person, one going on).
        set(_fixture_multi "${CMAKE_CURRENT_BINARY_DIR}/ui-fixture-multi.json")
        add_test(NAME dashboard.ui_fixture_multi
                 COMMAND zg-dashboard --write-state ${_fixture_multi} --scenario two-robots-person --steps 40)
        set_tests_properties(dashboard.ui_fixture_multi PROPERTIES FIXTURES_SETUP zg_ui_fixture)
        add_test(NAME dashboard.ui_view_tests
                 COMMAND "${ZG_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/view.test.js" ${_fixture} ${_fixture_multi})
        set_tests_properties(dashboard.ui_view_tests PROPERTIES FIXTURES_REQUIRED zg_ui_fixture)
    else()
        message(STATUS "node not found: dashboard UI view tests skipped")
    endif()
endif()
