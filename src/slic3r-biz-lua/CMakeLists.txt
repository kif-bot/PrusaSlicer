project(slic3r-biz-lua)

add_library(slic3r-biz-lua STATIC
        include/Slic3r/Biz/Lua/LuaEngine.hpp
        src/Slic3r/Biz/Lua/LuaEngine.cpp
        include/Slic3r/Biz/Lua/LuaException.hpp
        src/Slic3r/Biz/Lua/LuaException.cpp
        src/Slic3r/Biz/Lua/Base64Module.cpp
        src/Slic3r/Biz/Lua/JsonModule.cpp
        src/Slic3r/Biz/Lua/Sandbox.hpp
        src/Slic3r/Biz/Lua/Sandbox.cpp
)
target_include_directories(slic3r-biz-lua PUBLIC include)
target_include_directories(slic3r-biz-lua PRIVATE src)

find_package(Lua REQUIRED)

if(Lua_FOUND AND NOT TARGET Lua::Lua)
    add_library(Lua::Lua INTERFACE IMPORTED)
    set_target_properties(Lua::Lua PROPERTIES
            INTERFACE_INCLUDE_DIRECTORIES "${LUA_INCLUDE_DIR}"
            INTERFACE_LINK_LIBRARIES "${LUA_LIBRARIES}"
    )
endif()

# Lua randomizes the seed of its string hashes per state (luai_makeseed in lstate.c), which
# makes the iteration order of tables with string keys differ between runs. The Lua of the
# dependency bundle (deps/+Lua) is patched to use a fixed seed and exports
# lua_prusaslicer_fixedseed() as a marker of that patch. Refuse any other Lua library (for
# example a system one, or a dependency bundle built before the patch), since plugin results
# would not be reproducible. The check only compiles and links, so it also works when
# cross-compiling. Its result is cached per selected Lua (headers, libraries and their
# contents), so switching or rebuilding the dependency runs it again.
include(CheckCSourceCompiles)
include(CMakePushCheckState)
get_target_property(_slic3r_lua_includes Lua::Lua INTERFACE_INCLUDE_DIRECTORIES)
get_target_property(_slic3r_lua_libraries Lua::Lua INTERFACE_LINK_LIBRARIES)
set(_slic3r_lua_signature "${_slic3r_lua_includes}|${_slic3r_lua_libraries}")
foreach(_slic3r_lua_location IN LISTS _slic3r_lua_libraries)
    if(EXISTS "${_slic3r_lua_location}" AND NOT IS_DIRECTORY "${_slic3r_lua_location}")
        file(MD5 "${_slic3r_lua_location}" _slic3r_lua_hash)
        string(APPEND _slic3r_lua_signature "|${_slic3r_lua_hash}")
    endif()
endforeach()
if(NOT "${_slic3r_lua_signature}" STREQUAL "${SLIC3R_LUA_FIXED_SEED_CHECKED_FOR}")
    unset(SLIC3R_LUA_HAS_FIXED_SEED CACHE)
endif()
cmake_push_check_state(RESET)
set(CMAKE_REQUIRED_LIBRARIES Lua::Lua)
check_c_source_compiles([[
#include <lua.h>
extern unsigned int lua_prusaslicer_fixedseed(void);
int main(void) { return lua_prusaslicer_fixedseed() == 0u; }
]] SLIC3R_LUA_HAS_FIXED_SEED)
cmake_pop_check_state()
set(SLIC3R_LUA_FIXED_SEED_CHECKED_FOR "${_slic3r_lua_signature}" CACHE INTERNAL
    "The Lua that SLIC3R_LUA_HAS_FIXED_SEED was checked for")
if(NOT SLIC3R_LUA_HAS_FIXED_SEED)
    message(FATAL_ERROR
        "The Lua library found (headers '${_slic3r_lua_includes}', libraries "
        "'${_slic3r_lua_libraries}') was not built with the fixed string hash seed of the "
        "dependency bundle. Rebuild Lua from the dependency bundle (deps/+Lua) and point "
        "CMAKE_PREFIX_PATH to it.")
endif()

find_package(sol2 REQUIRED)
find_package(nlohmann_json 3.11 REQUIRED)
target_link_libraries(slic3r-biz-lua PUBLIC
    Lua::Lua
    sol2::sol2
    boost_headeronly
)
target_link_libraries(slic3r-biz-lua PRIVATE nlohmann_json::nlohmann_json)

if(SLIC3R_BUILD_TESTS)
    add_executable(slic3r-biz-lua-tests
        test/Slic3r/Biz/Lua/JsonBase64Tests.cpp
        test/Slic3r/Biz/Lua/LuaEngineTests.cpp
        test/Slic3r/Biz/Lua/PipelineSandboxTests.cpp
    )
    target_include_directories(slic3r-biz-lua-tests PRIVATE test)

    target_link_libraries(slic3r-biz-lua-tests PRIVATE slic3r-biz-lua Catch2::Catch2WithMain)

    add_test(NAME slic3r-biz-lua-tests
        COMMAND slic3r-biz-lua-tests ${CATCH_ALL_ARGS}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )
endif()
