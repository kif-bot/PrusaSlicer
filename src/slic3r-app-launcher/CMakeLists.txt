# Create a slic3r-app-launcher executable
# Process mainfests for various platforms.
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/../platform/msw/slic3r-app-launcher.rc.in ${CMAKE_CURRENT_BINARY_DIR}/slic3r-app-launcher.rc @ONLY)
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/../platform/msw/PrusaSlicer.manifest.in ${CMAKE_CURRENT_BINARY_DIR}/slic3r-app-launcher.manifest @ONLY)

add_executable(slic3r-app-launcher
    src/Slic3r/App/Launcher/main.cpp
    src/Slic3r/App/Launcher/ReadCLI.cpp
    src/Slic3r/App/Launcher/ReadCLI.hpp
    src/Slic3r/App/Launcher/SentryScope.hpp
    src/Slic3r/App/Launcher/SentryScope.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/slic3r-app-launcher.rc
)

if (MSVC AND SLIC3R_RELEASE_DEBUG_SYMBOLS)
    target_link_options(slic3r-app-launcher PRIVATE "$<$<CONFIG:RELEASE>:/DEBUG>")
endif()

find_package(CLI11 CONFIG REQUIRED)

target_include_directories(slic3r-app-launcher PRIVATE src)
target_link_libraries(slic3r-app-launcher PRIVATE slic3r-app-cli CLI11::CLI11)

slic3r_add_tracy(slic3r-app-launcher)

if (SLIC3R_SENTRY_DSN)
    find_package(sentry REQUIRED COMPONENTS crashpad)
    target_link_libraries(slic3r-app-launcher PRIVATE sentry::sentry)
    if(TARGET sentry_crashpad::crashpad_handler)
        message(STATUS "SENTRY crashpad handler target present")
        add_custom_command(
                TARGET slic3r-app-launcher POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy
                "$<TARGET_FILE:sentry_crashpad::crashpad_handler>"
                "$<TARGET_FILE_DIR:slic3r-app-launcher>"
                COMMENT "Copying crashpad_handler to build directory"
        )
        install(
            PROGRAMS "$<TARGET_FILE:sentry_crashpad::crashpad_handler>"
            DESTINATION "${CMAKE_INSTALL_BINDIR}"
        )
    else()
        message(STATUS "SENTRY crashpad handler target not present")
    endif ()
endif ()

if (SLIC3R_GUI)
    target_link_libraries(slic3r-app-launcher PRIVATE slic3r-app-desktop)
    target_compile_definitions(slic3r-app-launcher PRIVATE SLIC3R_GUI)

    if (MSVC AND SLIC3R_ENABLE_WEBKIT)
        find_file(WEBVIEW2_DLL_PATH
            NAMES WebView2Loader.dll
            PATH_SUFFIXES bin
        )
        if(NOT WEBVIEW2_DLL_PATH)
            message(FATAL_ERROR "WebView2Loader.dll not found!")
        endif()

        add_custom_command(TARGET slic3r-app-launcher POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy
            "${WEBVIEW2_DLL_PATH}"
            "$<TARGET_FILE_DIR:slic3r-app-launcher>"
        )
    endif()
endif()

if (MSVC)
    # Manifest is provided through PrusaSlicer.rc, don't generate your own.
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /MANIFEST:NO")
endif ()

slic3r_link_resources(slic3r-app-launcher ${SLIC3R_RESOURCES_DIR})
slic3r_app_extract_symbols(slic3r-app-launcher)

if (WIN32)
    prusaslicer_copy_dlls(slic3r-app-launcher)
endif ()

install(TARGETS slic3r-app-launcher RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")

if (SLIC3R_BUILD_TESTS)
    # The command line parser is a part of the launcher executable, the tests compile it too.
    add_executable(slic3r-app-launcher-tests
        src/Slic3r/App/Launcher/ReadCLI.cpp
        src/Slic3r/App/Launcher/ReadCLI.hpp
        test/Slic3r/App/Launcher/ReadCLITests.cpp
    )

    target_include_directories(slic3r-app-launcher-tests PRIVATE src)
    target_link_libraries(slic3r-app-launcher-tests PRIVATE slic3r-app-cli CLI11::CLI11 Catch2::Catch2WithMain)

    # The output tests run the launcher executable of the build tree. Only on Linux, where HOME
    # and XDG_CONFIG_HOME keep the run away from the profile (and the log file) of the user
    # running the tests, and only when the launcher finds the resources of the build tree
    # (not installed to a FHS prefix, not in a per-configuration folder).
    get_property(_launcher_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT SLIC3R_FHS AND NOT _launcher_multi_config)
        target_sources(slic3r-app-launcher-tests PRIVATE
            test/Slic3r/App/Launcher/LauncherOutputTests.cpp
        )
        add_dependencies(slic3r-app-launcher-tests slic3r-app-launcher)
        target_compile_definitions(slic3r-app-launcher-tests PRIVATE
            LAUNCHER_EXECUTABLE="$<TARGET_FILE:slic3r-app-launcher>"
            LAUNCHER_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data"
        )
    endif ()

    add_test(NAME slic3r-app-launcher-tests
        COMMAND slic3r-app-launcher-tests ${CATCH_ALL_ARGS}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )
    slic3r_set_test_timeout(slic3r-app-launcher-tests 900)

    if (WIN32)
        prusaslicer_copy_dlls(slic3r-app-launcher-tests)
    endif ()
endif ()
