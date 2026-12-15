set(SLIC3R_PLATFORM_FILES
    include/Slic3r/App/Platform/AbstractRenderModule.hpp
    src/Slic3r/App/Platform/AbstractRenderModule.cpp
    include/Slic3r/App/Platform/AbstractRenderCanvas.hpp
    src/Slic3r/App/Platform/AbstractRenderCanvas.cpp
    include/Slic3r/App/Platform/ImGuiInput.hpp
    src/Slic3r/App/Platform/ImGuiInput.cpp
    include/Slic3r/App/Platform/MouseEvent.hpp
    include/Slic3r/App/Platform/KeyboardEvent.hpp
    include/Slic3r/App/Platform/PlatformError.hpp
    include/Slic3r/App/Platform/KeyModifers.hpp
    include/Slic3r/App/Platform/KeyCode.hpp
    src/Slic3r/App/Platform/KeyCode.cpp
    include/Slic3r/App/Platform/KeyboardShortcut.hpp
    src/Slic3r/App/Platform/KeyboardShortcut.cpp
    include/Slic3r/App/Platform/ICommand.hpp
    include/Slic3r/App/Platform/CommandRegistry.hpp
    src/Slic3r/App/Platform/CommandRegistry.cpp
    include/Slic3r/App/Platform/CommandName.hpp
    src/Slic3r/App/Platform/ICommand.cpp
    include/Slic3r/App/Platform/IFileExplorerHandler.hpp
    include/Slic3r/App/Platform/IFileExplorerErrorListener.hpp
    include/Slic3r/Biz/Platform/IMainThreadDispatcher.hpp
    include/Slic3r/Biz/Platform/IRenderRequestHandler.hpp
    include/Slic3r/Biz/Platform/IMainWindowHandler.hpp
    src/Slic3r/App/Platform/StdMainThreadDispatcher.cpp
    include/Slic3r/App/Platform/StdMainThreadDispatcher.hpp
    include/Slic3r/App/Platform/CameraSynchData.hpp
    include/Slic3r/App/Platform/AnimationManager.hpp
    src/Slic3r/App/Platform/AnimationManager.cpp
    include/Slic3r/App/Platform/AbstractAnimation.hpp
    src/Slic3r/App/Platform/AbstractAnimation.cpp
    src/Slic3r/Biz/Platform/PlatformServices.cpp
    include/Slic3r/Biz/Platform/PlatformServices.hpp
    include/Slic3r/Biz/Platform/ListenerList.hpp
    include/Slic3r/Biz/Platform/Termination.hpp
    src/Slic3r/Biz/Platform/Termination.cpp
    include/Slic3r/Biz/Platform/TimerQueue.hpp
    src/Slic3r/Biz/Platform/TimerQueue.cpp
    include/Slic3r/Biz/Platform/ISecretStore.hpp
    include/Slic3r/Biz/Platform/ISingleInstanceChecker.hpp
    include/Slic3r/Biz/Platform/ListenerScope.hpp
    include/Slic3r/Biz/Platform/WithListeners.hpp
    include/Slic3r/Biz/Platform/JobManager/ProgressTracker.hpp
    src/Slic3r/Biz/Platform/JobManager/ProgressTracker.cpp
    include/Slic3r/Biz/Platform/JobManager/Job.hpp
    src/Slic3r/Biz/Platform/JobManager/Job.cpp
    include/Slic3r/Biz/Platform/JobManager/JobManager.hpp
    include/Slic3r/Biz/Platform/JobManager/IJobManagerStatusChangedListener.hpp
    include/Slic3r/Biz/Platform/BlacklistedLibraryCheck.hpp
    src/Slic3r/Biz/Platform/BlacklistedLibraryCheck.cpp
    include/Slic3r/Biz/Platform/IAppConfigProvider.hpp
    include/Slic3r/App/Platform/CommandExecutionNotifier.hpp
    src/Slic3r/App/Platform/CommandExecutionNotifier.cpp
    include/Slic3r/Biz/Platform/IAppInstanceMessageHandler.hpp
    include/Slic3r/Biz/Platform/IAppInstanceMessageContentListener.hpp
    include/Slic3r/App/Platform/OffscreenGLContext.hpp
    src/Slic3r/App/Platform/OffscreenGLContext.cpp
    src/Slic3r/App/Platform/NativeGLContext.hpp
)

# The native API of the offscreen OpenGL context.
if (EMSCRIPTEN)
    list(APPEND SLIC3R_PLATFORM_FILES src/Slic3r/App/Platform/NativeGLContextUnsupported.cpp)
elseif (WIN32)
    list(APPEND SLIC3R_PLATFORM_FILES src/Slic3r/App/Platform/NativeGLContextWGL.cpp)
elseif (APPLE)
    list(APPEND SLIC3R_PLATFORM_FILES src/Slic3r/App/Platform/NativeGLContextCGL.cpp)
else ()
    # libEGL is loaded at run time, only its headers are needed to build.
    find_path(SLIC3R_PLATFORM_EGL_INCLUDE_DIR EGL/egl.h HINTS ${OPENGL_EGL_INCLUDE_DIR})
    if (SLIC3R_PLATFORM_EGL_INCLUDE_DIR)
        list(APPEND SLIC3R_PLATFORM_FILES src/Slic3r/App/Platform/NativeGLContextEGL.cpp)
    else ()
        message(WARNING "EGL headers not found: the command line application will not render thumbnails.")
        list(APPEND SLIC3R_PLATFORM_FILES src/Slic3r/App/Platform/NativeGLContextUnsupported.cpp)
    endif ()
endif ()

if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
	list(APPEND SLIC3R_PLATFORM_FILES
        include/Slic3r/Biz/Platform/SecretStoreLinux.hpp
        src/Slic3r/Biz/Platform/SecretStoreLinux.cpp
    )
endif ()

add_library(slic3r-platform STATIC ${SLIC3R_PLATFORM_FILES})

target_include_directories(slic3r-platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(slic3r-platform PUBLIC slic3r-render slic3r-jthread)
if (SLIC3R_PLATFORM_EGL_INCLUDE_DIR)
    target_include_directories(slic3r-platform PRIVATE ${SLIC3R_PLATFORM_EGL_INCLUDE_DIR})
    target_link_libraries(slic3r-platform PRIVATE ${CMAKE_DL_LIBS})
endif ()


# Doxygen
add_target_to_doxygen(slic3r-platform)
slic3r_add_tracy(slic3r-platform)

if(SLIC3R_BUILD_TESTS)
    set(SLIC3R_PLATFORM_TEST_FILES
        test/Slic3r/App/Platform/StdMainThreadDispatcherTests.cpp
        test/Slic3r/Biz/Platform/JobManager/JobManagerTests.cpp
        test/Slic3r/Biz/Platform/ListenerListTests.cpp
        test/Slic3r/Biz/Platform/PlatformServicesTests.cpp
        test/Slic3r/App/Platform/OffscreenGLContextTests.cpp
    )
    if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
        list(APPEND SLIC3R_PLATFORM_TEST_FILES
            test/Slic3r/Biz/Platform/SecretStoreLinuxTests.cpp
        )
    endif ()
    add_executable(slic3r-platform-tests ${SLIC3R_PLATFORM_TEST_FILES})
    target_include_directories(slic3r-platform-tests PRIVATE test src)
    target_link_libraries(slic3r-platform-tests PRIVATE slic3r-platform Catch2::Catch2WithMain)

    # The offscreen context tests compile the shaders of the render layer.
    set(PLATFORM_TEST_RESOURCES_DIR ${CMAKE_SOURCE_DIR}/resources)
    file(TO_NATIVE_PATH "${PLATFORM_TEST_RESOURCES_DIR}" PLATFORM_TEST_RESOURCES_DIR)
    target_compile_definitions(slic3r-platform-tests PRIVATE PLATFORM_TEST_RESOURCES_DIR=R"\(${PLATFORM_TEST_RESOURCES_DIR}\)")
    set(PLATFORM_TEST_EMPTY_RESOURCES_DIR ${CMAKE_CURRENT_BINARY_DIR}/empty-resources)
    file(MAKE_DIRECTORY ${PLATFORM_TEST_EMPTY_RESOURCES_DIR})
    file(TO_NATIVE_PATH "${PLATFORM_TEST_EMPTY_RESOURCES_DIR}" PLATFORM_TEST_EMPTY_RESOURCES_DIR)
    target_compile_definitions(slic3r-platform-tests PRIVATE PLATFORM_TEST_EMPTY_RESOURCES_DIR=R"\(${PLATFORM_TEST_EMPTY_RESOURCES_DIR}\)")

    add_test(NAME slic3r-platform-tests
        COMMAND slic3r-platform-tests ${CATCH_ALL_ARGS}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )
    slic3r_set_test_timeout(slic3r-platform-tests 300)
    add_test(NAME slic3r-platform-tests-no-shaders
        COMMAND slic3r-platform-tests "[OffscreenGLContextNoShaders]" ${CATCH_ALL_ARGS}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )
    slic3r_set_test_timeout(slic3r-platform-tests-no-shaders 300)
    # Catch2 exits with 4 when the test is skipped, i.e. there is no OpenGL driver.
    set_tests_properties(slic3r-platform-tests-no-shaders PROPERTIES SKIP_RETURN_CODE 4)

    # The offscreen context without an OpenGL driver: libglvnd finds no EGL driver in an empty
    # vendor directory. Only where the EGL library is libglvnd, which has the vendor directories;
    # another EGL library ignores the variables.
    if (SLIC3R_PLATFORM_EGL_INCLUDE_DIR
        AND (EXISTS /usr/share/glvnd/egl_vendor.d OR EXISTS /etc/glvnd/egl_vendor.d))
        set(SLIC3R_PLATFORM_NO_EGL_VENDORS_DIR ${CMAKE_CURRENT_BINARY_DIR}/no-egl-vendors)
        file(MAKE_DIRECTORY ${SLIC3R_PLATFORM_NO_EGL_VENDORS_DIR})
        add_test(NAME slic3r-platform-tests-no-gl-driver
            COMMAND slic3r-platform-tests "[OffscreenGLContextNoDriver]" ${CATCH_ALL_ARGS}
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        slic3r_set_test_timeout(slic3r-platform-tests-no-gl-driver 300)
        set_tests_properties(slic3r-platform-tests-no-gl-driver PROPERTIES
            ENVIRONMENT "__EGL_VENDOR_LIBRARY_DIRS=${SLIC3R_PLATFORM_NO_EGL_VENDORS_DIR};__EGL_VENDOR_LIBRARY_FILENAMES="
        )
    endif ()
endif()
