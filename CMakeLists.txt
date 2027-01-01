cmake_minimum_required(VERSION 3.21)
project(PropertyTrading VERSION 0.9.1 LANGUAGES CXX)

set(CMAKE_CXX_EXTENSIONS OFF)
set(PROPERTY_GAME_VERSION_SUFFIX "" CACHE STRING "Release suffix (empty for stable, or -beta.N)")
if(NOT PROPERTY_GAME_VERSION_SUFFIX MATCHES "^(-beta(\\.[1-9][0-9]*)?)?$")
    message(FATAL_ERROR "Invalid release suffix")
endif()
option(PROPERTY_GAME_WARNINGS_AS_ERRORS "Treat first-party compiler warnings as errors" OFF)
option(PROPERTY_GAME_FETCH_CATCH2 "Fetch pinned Catch2 if no suitable installation exists" ON)

option(PROPERTY_GAME_BUILD_GUI "Build the SDL3 graphical application" OFF)
option(PROPERTY_GAME_FETCH_SDL3 "Fetch the selected SDL3 release if not installed" ON)

include(CTest)
include(GNUInstallDirs)

function(property_game_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/W4;/permissive->")
        if(PROPERTY_GAME_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/WX>")
        endif()
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic;-Wconversion;-Wsign-conversion>")
        if(PROPERTY_GAME_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Werror>")
        endif()
    endif()
endfunction()

configure_file(cmake/version.hpp.in generated/property_game/version.hpp @ONLY)

add_library(property_game_engine STATIC
    src/engine/engine.cpp
    src/engine/money.cpp
    src/engine/board.cpp
    src/engine/rules.cpp
    src/engine/rule_configuration.cpp
    src/engine/rule_changes.cpp
    src/engine/game_state.cpp
    src/engine/personality.cpp
    src/engine/decisions.cpp
    src/engine/ai_controller.cpp
    src/engine/acquisition_ai.cpp
    src/engine/finance_ai.cpp
    src/engine/trade_ai.cpp
    src/engine/dice.cpp
    src/engine/luck.cpp
    src/engine/cheating.cpp
    src/engine/turns.cpp
    src/engine/speed_die.cpp
    src/engine/victory.cpp
    src/engine/transactions.cpp
    src/engine/development.cpp
    src/engine/trades.cpp
    src/engine/debt.cpp
    src/engine/cards.cpp
    src/engine/card_actions.cpp
    src/engine/statistics.cpp
    src/engine/advanced_controls.cpp
    src/engine/save_game.cpp
    src/engine/save_validation.cpp
)
add_library(property_game::engine ALIAS property_game_engine)
target_compile_features(property_game_engine PUBLIC cxx_std_20)
target_include_directories(property_game_engine
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated"
)
property_game_warnings(property_game_engine)

add_executable(monopoly src/cli/main.cpp)
target_link_libraries(monopoly PRIVATE property_game::engine)
property_game_warnings(monopoly)

if(WIN32)
    enable_language(RC)
    function(monopoly_windows_version target description)
        set(MONOPOLY_EXE_NAME "${target}.exe")
        set(MONOPOLY_EXE_DESCRIPTION "${description}")
        configure_file(cmake/windows-version.rc.in "generated/${target}-version.rc" @ONLY)
        target_sources(${target} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated/${target}-version.rc")
    endfunction()
    monopoly_windows_version(monopoly "Monopoly Retro command-line application")
endif()

add_executable(monopoly-simulate tools/ai_simulate.cpp)
if(WIN32)
    monopoly_windows_version(monopoly-simulate "Monopoly Retro simulator")
endif()
property_game_warnings(monopoly-simulate)

# The application controller has no SDL dependency and is tested headlessly.
add_library(property_game_application STATIC src/app/application.cpp)
target_link_libraries(property_game_application PUBLIC property_game::engine)
add_library(property_game::application ALIAS property_game_application)
target_link_libraries(monopoly-simulate PRIVATE property_game::application)
property_game_warnings(property_game_application)

install(TARGETS monopoly monopoly-simulate RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")

if(PROPERTY_GAME_BUILD_GUI)
    find_package(SDL3 3.2 CONFIG QUIET)
    if(NOT TARGET SDL3::SDL3)
        if(NOT PROPERTY_GAME_FETCH_SDL3)
            message(FATAL_ERROR "SDL3 >= 3.2 is required for the GUI. Install SDL3 or enable PROPERTY_GAME_FETCH_SDL3.")
        endif()
        include(FetchContent)
        set(SDL_SHARED OFF CACHE BOOL "" FORCE)
        set(SDL_STATIC ON CACHE BOOL "" FORCE)
        set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
        set(SDL_TESTS OFF CACHE BOOL "" FORCE)
        set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(SDL3
            GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
            GIT_TAG release-3.2.10
            GIT_SHALLOW TRUE
        )
        FetchContent_MakeAvailable(SDL3)
    endif()
    add_executable(monopoly-gui src/gui/main.cpp src/gui/retro_ui.cpp src/gui/preferences.cpp src/gui/board_view.cpp src/gui/board_art.cpp src/gui/new_game.cpp src/gui/sound.cpp)
    # SDL_main.h supplies the Windows GUI entry point. Keep the CLI a console app.
    if(WIN32)
        set_target_properties(monopoly-gui PROPERTIES WIN32_EXECUTABLE TRUE)
        monopoly_windows_version(monopoly-gui "Monopoly Retro")
        include(FetchContent)
        set(JSON_BuildTests OFF CACHE INTERNAL "")
        set(JSON_Install OFF CACHE INTERNAL "")
        FetchContent_Declare(nlohmann_json
            GIT_REPOSITORY https://github.com/nlohmann/json.git
            GIT_TAG v3.11.3
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(nlohmann_json)
        target_sources(monopoly-gui PRIVATE src/gui/windows_update.cpp)
        target_link_libraries(monopoly-gui PRIVATE nlohmann_json::nlohmann_json winhttp bcrypt advapi32)
        target_include_directories(monopoly-gui PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
    endif()
    target_link_libraries(monopoly-gui PRIVATE property_game::application SDL3::SDL3)
    property_game_warnings(monopoly-gui)
    install(TARGETS monopoly-gui RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
    if(UNIX AND NOT APPLE)
        install(FILES assets/io.github.username227.MonopolyRetro.desktop
            DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
        foreach(icon_size IN ITEMS 16 24 32 48 64 128 256 512)
            install(FILES "assets/icons/monopoly-retro-${icon_size}.png"
                DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/${icon_size}x${icon_size}/apps"
                RENAME io.github.username227.MonopolyRetro.png)
        endforeach()
    endif()
endif()

if(BUILD_TESTING)
    find_package(Catch2 3.8.1 CONFIG QUIET)
    if(NOT Catch2_FOUND)
        if(NOT PROPERTY_GAME_FETCH_CATCH2)
            message(FATAL_ERROR "Catch2 >= 3.8.1 (v3) is required for tests. Install it or enable PROPERTY_GAME_FETCH_CATCH2.")
        endif()
        include(FetchContent)
        FetchContent_Declare(Catch2
            GIT_REPOSITORY https://github.com/catchorg/Catch2.git
            GIT_TAG 2b60af89e23d28eefc081bc930831ee9d45ea58b # v3.8.1
        )
        FetchContent_MakeAvailable(Catch2)
        list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
    endif()

    add_executable(property_game_tests
        tests/foundation_tests.cpp
        tests/application_tests.cpp
        tests/board_tests.cpp
        tests/game_state_tests.cpp
        tests/personality_tests.cpp
        tests/acquisition_ai_tests.cpp
        tests/finance_ai_tests.cpp
        tests/trade_ai_tests.cpp
        tests/strategy_ai_tests.cpp
        tests/ai_controller_tests.cpp
        tests/rules_tests.cpp
        tests/rule_configuration_tests.cpp
        tests/rule_change_tests.cpp
        tests/economic_rules_tests.cpp
        tests/victory_tests.cpp
        tests/speed_die_tests.cpp
        tests/luck_tests.cpp
        tests/cheating_tests.cpp
        tests/rewards_tests.cpp
        tests/turn_tests.cpp
        tests/transaction_tests.cpp
        tests/development_tests.cpp
        tests/trade_tests.cpp
        tests/debt_tests.cpp
        tests/card_tests.cpp
        tests/statistics_tests.cpp
        tests/history_tests.cpp
        tests/advanced_controls_tests.cpp
        tests/save_game_tests.cpp
        tests/integration_tests.cpp
    )
    target_link_libraries(property_game_tests PRIVATE property_game::application Catch2::Catch2WithMain)
    property_game_warnings(property_game_tests)
    include(Catch)
    catch_discover_tests(property_game_tests)

    if(PROPERTY_GAME_BUILD_GUI)
        add_test(NAME gui.smoke COMMAND monopoly-gui --smoke-test)
        set_tests_properties(gui.smoke PROPERTIES
            ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy"
            PASS_REGULAR_EXPRESSION "SDL3 foundation smoke OK"
            TIMEOUT 30)
    endif()

    add_test(NAME ai.simulator_smoke COMMAND monopoly-simulate 1 42 1000 timed)
    set_tests_properties(ai.simulator_smoke PROPERTIES PASS_REGULAR_EXPRESSION "completed=1 capped=0")
    add_test(NAME ai.mixed_trade_calibration_smoke COMMAND monopoly-simulate 1 101 1000 mixed-human)
    set_tests_properties(ai.mixed_trade_calibration_smoke PROPERTIES PASS_REGULAR_EXPRESSION "mixed-human moves=30.*capped=0")
    add_test(NAME cli.version COMMAND monopoly --version)
    set_tests_properties(cli.version PROPERTIES PASS_REGULAR_EXPRESSION "monopoly ${PROJECT_VERSION}")
    add_test(NAME cli.help COMMAND monopoly --help)
    set_tests_properties(cli.help PROPERTIES PASS_REGULAR_EXPRESSION "Usage: monopoly")
    add_test(NAME cli.startup COMMAND monopoly)
    set_tests_properties(cli.startup PROPERTIES PASS_REGULAR_EXPRESSION "Headless engine available")
    add_test(NAME cli.board COMMAND monopoly --board)
    set_tests_properties(cli.board PROPERTIES PASS_REGULAR_EXPRESSION "39: Boardwalk")
    add_test(NAME cli.setup COMMAND monopoly --new-game Alice Bob)
    set_tests_properties(cli.setup PROPERTIES PASS_REGULAR_EXPRESSION "Initialized 2 players")
    add_test(NAME cli.start_order COMMAND monopoly --start-game 42 Alice Bob)
    set_tests_properties(cli.start_order PROPERTIES PASS_REGULAR_EXPRESSION "First player:")
    add_test(NAME cli.invalid_seed COMMAND monopoly --start-game invalid Alice Bob)
    set_tests_properties(cli.invalid_seed PROPERTIES WILL_FAIL TRUE)
    add_test(NAME cli.invalid_setup COMMAND monopoly --new-game Alice)
    set_tests_properties(cli.invalid_setup PROPERTIES WILL_FAIL TRUE)
    add_test(NAME cli.invalid_argument COMMAND monopoly --invalid)
    set_tests_properties(cli.invalid_argument PROPERTIES WILL_FAIL TRUE)
endif()
